import test from 'node:test'
import assert from 'node:assert/strict'
import {readNqsv,createNqsvIndex,stringifyNqsvRow} from '../Runtime/nqsv.mjs'
const bytes=s=>new TextEncoder().encode(s)
async function collect(s,opts){
  async function* chunks(){for(const b of bytes(s))yield Uint8Array.of(b)}
  const out=[];for await(const r of readNqsv(chunks(),opts))out.push(r);return out
}
const example='@schema id:u32 name:str active:bool country:str\n@inherit country\n\n1 James 1 Kenya\n2 John 1\n3 Mary 0\n4 Jane 1'
test('optional schema, inheritance and compact boolean, one-byte chunks',async()=>{
  assert.deepEqual(await collect(example),[
    {id:1,name:'James',active:true,country:'Kenya'},
    {id:2,name:'John',active:true,country:'Kenya'},
    {id:3,name:'Mary',active:false,country:'Kenya'},
    {id:4,name:'Jane',active:true,country:'Kenya'}])
  assert.deepEqual(await collect('id active\n1 0\n2 1'),[{id:1,active:0},{id:2,active:1}])
  await assert.rejects(collect('id name\n1'),/width/)
  assert.deepEqual(await collect('a b\r\n'+stringifyNqsvRow(['é space',true])),[{a:'é space',b:true}])
})
const compressed='@schema id:u32 name:str active:bool country:str\n@delta id\n@dict country Kenya Uganda\n@inherit country\n@default active 1\n1 James ~ $0\n~+1 John 0\n@block\n10 Mary ~ $1\n~+2 Jane 1\n'
test('defaults, dictionary, delta, checkpoint and indexed access',async()=>{
  const expected=[{id:1,name:'James',active:true,country:'Kenya'},{id:2,name:'John',active:false,country:'Kenya'},{id:10,name:'Mary',active:true,country:'Uganda'},{id:12,name:'Jane',active:true,country:'Uganda'}]
  assert.deepEqual(await collect(compressed),expected)
  const index=createNqsvIndex(bytes(compressed),{stride:2})
  assert.equal(index.rowCount,4);assert.equal(index.blockCount,2)
  expected.forEach((r,i)=>assert.deepEqual(index.row(i),r))
  assert.deepEqual([...index.block(1)],expected.slice(2))
  assert.deepEqual([...index.block(0)],expected.slice(0,2))
  assert.throws(()=>index.row(4),/range/)
  assert.deepEqual(createNqsvIndex(bytes(example),{stride:1}).row(3),(await collect(example))[3])
  assert.deepEqual(createNqsvIndex(bytes('a b\n1 2\n3 4')).row(1),{a:3,b:4})
})
test('reject ambiguous or invalid schema, values and checkpoints',async()=>{
  for(const s of [
    '@schema x:u32 x:str\n1 a','@schema x:unknown\n1','@schema x:bool\n2',
    '@schema x:u32\n4294967296','@schema x:u32\n-1','@schema x:u32\n1.5',
    '@schema x:u32\n"1"','@schema x:str\n@inherit y\na',
    '@schema x:str\n@inherit x\n~','@schema x:str\n@dict x a b\n$2',
    '@schema x:u8\n@delta x\n255\n~+1','@schema x:u8\n@delta x\n~+1',
    '@schema x:u8\n@delta x\n1\n@block\n~+1','@schema x:str\n@inherit x\na\n@block\n~',
    '@schema x:str\na\n@default x b','@schema x:str\n@dict x a a\na',
    '@schema x:str\n"a"b','@schema x:bool\ntrue false','@schema x:str y:str\na',
    '@schema x:f32\n1e39','@schema x:bool\n"1"','@schema x:str\n@unknown'
  ]){await assert.rejects(collect(s));assert.throws(()=>createNqsvIndex(bytes(s)))}
  await assert.rejects(collect(example,{maxRecords:1}),/count/)
  await assert.rejects(collect(example,{maxLineBytes:10}),/large/)
  await assert.rejects(collect(example,{maxMetadataBytes:10}),/metadata/)
})
test('quoted markers, nullable and explicit override',async()=>{
  const s='@schema x:str y:bool?\n@dict x Kenya Uganda\n@default y null\n"$0"\n"~" 1\n"@block" 0\n'
  assert.deepEqual(await collect(s),[{x:'$0',y:null},{x:'~',y:true},{x:'@block',y:false}])
})
