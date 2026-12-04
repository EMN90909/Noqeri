import test from 'node:test'
import assert from 'node:assert/strict'
import {readNqsv,parseNqsvRow,stringifyNqsvRow} from '../Runtime/nqsv.mjs'
const enc=new TextEncoder()
async function rows(s){const a=[];for await(const r of readNqsv(Array.from(enc.encode(s),b=>Uint8Array.of(b))))a.push(r);return a}
test('compact table with typed scalar identity',async()=>{assert.deepEqual(await rows('id name active\r\n1 Noqeri true\n2 "Noqeri AI" false'),[{id:1,name:'Noqeri',active:true},{id:2,name:'Noqeri AI',active:false}]);const r=[1,'true',true,null,'a b'];assert.deepEqual(parseNqsvRow(stringifyNqsvRow(r)),r)})
test('bad records',async()=>{for(const s of ['','a a\n1 2','a b\n1','a b\n1,2','a\n[1]','a\n\n'])await assert.rejects(rows(s))})
