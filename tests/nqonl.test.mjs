import test from 'node:test'
import assert from 'node:assert/strict'
import {readNqonl,writeNqonl,parseNqonlRecord,stringifyNqonlRecord} from '../Runtime/nqonl.mjs'
const enc=new TextEncoder()
const collect=async iter=>{const a=[];for await(const v of iter)a.push(v);return a}
test('portable values and escaped lines',()=>{for(const v of [{id:1,text:'hello\nworld',nested:{tags:['a','b']}},[1,true,null,'😀'],42,'true',null,{}]){const s=stringifyNqonlRecord(v);assert.ok(!s.includes('\n'));assert.equal(JSON.stringify(parseNqonlRecord(s)),JSON.stringify(v))}})
test('chunk boundaries, CRLF, UTF8, final record',async()=>{const bytes=enc.encode('{id = 1 text = "😀"}\r\n[1 2]\ntrue');const out=await collect(readNqonl(Array.from(bytes,b=>Uint8Array.of(b))));assert.equal(JSON.stringify(out),JSON.stringify([{id:1,text:'😀'},[1,2],true]))})
test('writer has final LF and no blank records',async()=>{const b=await collect(writeNqonl([{},null,'a']));assert.equal(b.map(x=>new TextDecoder().decode(x)).join(''),'{}\nnull\na\n');assert.deepEqual(await collect(readNqonl([])),[])})
test('malformed inputs fail closed',async()=>{for(const s of ['','{x=1 x=2}','{} trailing','//comment','{x=1 /* hi */}','\ufeff{}','"\\ud800"','1e999','"raw\tcontrol"','['.repeat(33)+']'.repeat(33)])assert.throws(()=>parseNqonlRecord(s));await assert.rejects(collect(readNqonl([enc.encode('{}\n\n')])),/line 2/);await assert.rejects(collect(readNqonl([Uint8Array.of(0xff,10)])),/UTF-8/);await assert.rejects(collect(readNqonl([enc.encode('123456')],{maxLineBytes:4})),/byte limit/);await assert.rejects(collect(readNqonl([enc.encode('1\n2\n')],{maxRecords:1})),/record count/)})
