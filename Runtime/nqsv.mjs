// SPDX-License-Identifier: MIT OR Apache-2.0
import {parseNqonlRecord,stringifyNqonlRecord} from './nqonl.mjs'
const scalar=v=>v===null||['string','number','boolean'].includes(typeof v)
export function parseNqsvRow(s){
  if(typeof s!=='string'||!s.trim()||/[\r\n]/.test(s))throw Error('invalid NQSV row')
  // Use NQONL scalar semantics, but no unquoted commas, nested values or typed literals.
  let quoted=false,escaped=false
  for(const c of s){if(quoted){if(escaped)escaped=false;else if(c==='\\')escaped=true;else if(c==='"')quoted=false}else if(c==='"')quoted=true;else if(',[]{}'.includes(c))throw Error('invalid NQSV delimiter or nested value')}
  const row=parseNqonlRecord('['+s+']')
  if(!row.length||!row.every(scalar))throw Error('NQSV cells must be scalars')
  return row
}
export function stringifyNqsvRow(row){
  if(!Array.isArray(row)||!row.length||!row.every(scalar))throw Error('NQSV cells must be scalars')
  return stringifyNqonlRecord(row).slice(1,-1)
}
export async function* readNqsv(chunks,{maxLineBytes=1048574,maxRecords=Number.MAX_SAFE_INTEGER}={}){
  if(!Number.isSafeInteger(maxLineBytes)||maxLineBytes<1||maxLineBytes>1048574||!Number.isSafeInteger(maxRecords)||maxRecords<0)throw Error('invalid NQSV limits')
  let parts=[],size=0,header=null,n=0
  const decoder=new TextDecoder('utf-8',{fatal:true,ignoreBOM:true})
  function append(p){size+=p.length;if(size>maxLineBytes+1)throw Error('NQSV line too large');if(p.length)parts.push(p.slice())}
  function take(terminated){const b=new Uint8Array(size);let i=0;for(const p of parts){b.set(p,i);i+=p.length}size=0;parts=[];let end=b.length;if(terminated&&end&&b[end-1]===13)end--;if(end>maxLineBytes)throw Error('NQSV line too large');return parseNqsvRow(decoder.decode(b.subarray(0,end)))}
  function record(row){
    if(!header){if(!row.every(x=>typeof x==='string'&&x.length)||new Set(row).size!==row.length)throw Error('NQSV header must have unique nonempty string names');header=row;return null}
    if(++n>maxRecords||row.length!==header.length)throw Error('NQSV row count or width mismatch')
    return Object.fromEntries(header.map((k,i)=>[k,row[i]]))
  }
  for await(const chunk of chunks){if(!(chunk instanceof Uint8Array))throw Error('NQSV requires byte chunks');let at=0;for(let i=0;i<chunk.length;i++)if(chunk[i]===10){append(chunk.subarray(at,i));const r=record(take(true));if(r)yield r;at=i+1}append(chunk.subarray(at))}
  if(size){const r=record(take(false));if(r)yield r}
  if(!header)throw Error('NQSV header required')
}
