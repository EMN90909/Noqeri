import test from 'node:test'
import assert from 'node:assert/strict'
import {readNqonl,writeNqonl,parseNqonlRecord,stringifyNqonlRecord,typedNqonl,NqonlTyped} from '../Runtime/nqonl.mjs'
const enc=new TextEncoder()
const collect=async iter=>{const a=[];for await(const v of iter)a.push(v);return a}
test('portable values and escaped lines',()=>{for(const v of [{id:1,text:'hello\nworld',nested:{tags:['a','b']}},[1,true,null,'😀'],42,'true',null,{}]){const s=stringifyNqonlRecord(v);assert.ok(!s.includes('\n'));assert.equal(JSON.stringify(parseNqonlRecord(s)),JSON.stringify(v))}})
test('chunk boundaries, CRLF, UTF8, final record',async()=>{const bytes=enc.encode('{id = 1 text = "😀"}\r\n[1 2]\ntrue');const out=await collect(readNqonl(Array.from(bytes,b=>Uint8Array.of(b))));assert.equal(JSON.stringify(out),JSON.stringify([{id:1,text:'😀'},[1,2],true]))})
test('writer has final LF and no blank records',async()=>{const b=await collect(writeNqonl([{},null,'a']));assert.equal(b.map(x=>new TextDecoder().decode(x)).join(''),'{}\nnull\na\n');assert.deepEqual(await collect(readNqonl([])),[])})
test('malformed inputs fail closed',async()=>{for(const s of ['','{x=1 x=2}','{} trailing','//comment','{x=1 /* hi */}','\ufeff{}','"\\ud800"','1e999','"raw\tcontrol"','['.repeat(33)+']'.repeat(33)])assert.throws(()=>parseNqonlRecord(s));await assert.rejects(collect(readNqonl([enc.encode('{}\n\n')])),/line 2/);await assert.rejects(collect(readNqonl([Uint8Array.of(0xff,10)])),/UTF-8/);await assert.rejects(collect(readNqonl([enc.encode('123456')],{maxLineBytes:4})),/byte limit/);await assert.rejects(collect(readNqonl([enc.encode('1\n2\n')],{maxRecords:1})),/record count/)})

test('short object notation and old syntax both readable',()=>{
  const v={id:7,meta:{dtype:'f16',shape:[2,4]},active:true}
  assert.equal(stringifyNqonlRecord(v),'id=7 meta{dtype=f16 shape=[2 4]} active=true')
  assert.equal(stringifyNqonlRecord(v,{style:'legacy'}),'{id = 7 meta = {dtype = f16 shape = [2 4]} active = true}')
  assert.equal(JSON.stringify(parseNqonlRecord(stringifyNqonlRecord(v))),JSON.stringify(v))
  assert.equal(JSON.stringify(parseNqonlRecord(stringifyNqonlRecord(v,{style:'legacy'}))),JSON.stringify(v))
  assert.equal(parseNqonlRecord('"a=b"'),'a=b')
})
test('exact integer, float bits and byte control',()=>{
  const x=parseNqonlRecord('offset=@u64[0xffffffffffffffff] q=@i4[-8] bits=@f32[0x3f800000] payload=@bytes[deadbeef]')
  assert.ok(x.offset instanceof NqonlTyped);assert.equal(x.offset.asBigInt(),18446744073709551615n)
  assert.deepEqual([...x.payload.asBytes()],[222,173,190,239])
  assert.equal(stringifyNqonlRecord(x),'offset=@u64[18446744073709551615] q=@i4[-8] bits=@f32[0x3f800000] payload=@bytes[deadbeef]')
  assert.equal(typedNqonl('u8',255).asBigInt(),255n)
  for(const s of ['@u8[256]','@i4[-9]','@u64[-1]','@f32[0x1234]','@bytes[abc]','@wat[1]'])assert.throws(()=>parseNqonlRecord(s))
  assert.equal(parseNqonlRecord('0xff'),'0xff')
  assert.throws(()=>stringifyNqonlRecord(x,{style:'legacy'}))
})

test('optional quotes preserve ambiguous strings and compact ordinary values',async()=>{
  const lines=['id=2 name="Noqeri AI" active=true','id=1 name=Noqeri active=true tags=[ai native]','id=3 value="true" enabled=true']
  const records=await collect(readNqonl([enc.encode(lines.join('\n')+'\n')]))
  assert.equal(records[0].name,'Noqeri AI');assert.equal(records[0].active,true)
  assert.equal(records[1].name,'Noqeri');assert.deepEqual(records[1].tags,['ai','native'])
  assert.equal(records[2].value,'true');assert.equal(records[2].enabled,true)
  assert.deepEqual(records.map(r=>stringifyNqonlRecord(r)),lines)
  const mixed=parseNqonlRecord('values=[true "true" false "false" null "null" 42 "42" 1e3 "1e3" "" "Noqeri AI" "@u8[255]"]')
  assert.deepEqual(mixed.values,[true,'true',false,'false',null,'null',42,'42',1000,'1e3','','Noqeri AI','@u8[255]'])
  assert.deepEqual(parseNqonlRecord(stringifyNqonlRecord(mixed)).values,mixed.values)
  assert.equal(stringifyNqonlRecord(parseNqonlRecord('name="Noqeri"')),'name=Noqeri')
  assert.equal(stringifyNqonlRecord({text:'a=b',path:'https://example.com',message:'He said "hi"'}),'text="a=b" path="https://example.com" message="He said \\"hi\\""')
  assert.throws(()=>parseNqonlRecord('name=Noqeri AI active=true'))
})
