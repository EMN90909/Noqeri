// SPDX-License-Identifier: MIT OR Apache-2.0
import {parseNqonValue} from './nqon.mjs'
export const NQONL_MAX_LINE_BYTES = 1024 * 1024
export const NQONL_MAX_DEPTH = 32
const encoder = new TextEncoder()
const decoder = new TextDecoder('utf-8', {fatal:true,ignoreBOM:true})
const ident = /^[A-Za-z_][A-Za-z0-9_-]*$/
const number = /^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?$/
const reserved = new Set(['true','false','null'])
function limit(n) {
  if (!Number.isSafeInteger(n) || n<1 || n>64*1024*1024) throw new RangeError('invalid NQONL line limit')
  return n
}
function error(line,message) {return new SyntaxError('NQONL line '+line+': '+message)}
function scan(s,line) {
  if (!s.trim()) throw error(line,'blank record')
  if (s.includes('\r') || s.includes('\n') || s.includes('\ufeff')) throw error(line,'raw newline or BOM')
  let quoted=false, escaped=false, depth=0
  for(let i=0;i<s.length;i++){
    const c=s[i]
    if(quoted){if(escaped)escaped=false;else if(c==='\\')escaped=true;else if(c==='"')quoted=false;else if(c.charCodeAt(0)<32)throw error(line,'unescaped control character')}
    else if(c==='"')quoted=true
    else if(c==='/'&&(s[i+1]==='/'||s[i+1]==='*'))throw error(line,'comments not allowed')
    else if(c==='{'||c==='['){if(++depth>NQONL_MAX_DEPTH)throw error(line,'nesting limit')}
    else if(c==='}'||c===']')depth--
    else if(c.charCodeAt(0)<32&&c!=='\t')throw error(line,'control character')
  }
}
function unicode(s){
  for(let i=0;i<s.length;i++){const c=s.charCodeAt(i);if(c>=0xd800&&c<=0xdbff){const d=s.charCodeAt(++i);if(!(d>=0xdc00&&d<=0xdfff))throw new TypeError('unpaired surrogate')}else if(c>=0xdc00&&c<=0xdfff)throw new TypeError('unpaired surrogate')}
}
function quote(s){unicode(s);return JSON.stringify(s).replace(/\ufeff/g,'\\ufeff')}
function str(s){return s.length&&!reserved.has(s)&&!number.test(s)&&!s.includes('//')&&!s.includes('/*')&&/^[A-Za-z0-9_./@:+-]+$/.test(s)?s:quote(s)}
function compact(v,depth=0){
  if(typeof v==='string')return str(v)
  if(typeof v==='number'){if(!Number.isFinite(v))throw new TypeError('nonfinite number');return String(v)}
  if(v===null||typeof v==='boolean')return String(v)
  if(depth>=NQONL_MAX_DEPTH)throw new RangeError('NQONL nesting limit')
  if(Array.isArray(v))return '['+Array.from(v,x=>compact(x,depth+1)).join(' ')+']'
  if(v&&typeof v==='object'&&(Object.getPrototypeOf(v)===null||Object.getPrototypeOf(v)===Object.prototype))return '{'+Object.entries(v).map(([k,x])=>(ident.test(k)?k:quote(k))+' = '+compact(x,depth+1)).join(' ')+'}'
  throw new TypeError('unsupported NQONL value')
}
export function stringifyNqonlRecord(value,{maxLineBytes=NQONL_MAX_LINE_BYTES}={}){
  const s=compact(value);if(encoder.encode(s).length>limit(maxLineBytes))throw new RangeError('NQONL line too large');return s
}
export function parseNqonlRecord(text,{line=1,maxLineBytes=NQONL_MAX_LINE_BYTES}={}){
  if(typeof text!=='string')throw new TypeError('expected NQONL text')
  if(encoder.encode(text).length>limit(maxLineBytes))throw error(line,'record exceeds byte limit')
  scan(text,line)
  try{const v=parseNqonValue(text,{source:'<nqonl>'});compact(v);return v}catch(e){throw error(line,e.message)}
}
// Accept byte chunks, including a UTF-8 code point split across chunks.
// Memory is bounded to one line plus the supplied chunk.
export async function* readNqonl(chunks,{maxLineBytes=NQONL_MAX_LINE_BYTES,maxRecords=Number.MAX_SAFE_INTEGER}={}){
  const cap=limit(maxLineBytes);if(!Number.isSafeInteger(maxRecords)||maxRecords<0)throw new RangeError('invalid record limit')
  let parts=[],size=0,line=0
  function append(p){size+=p.length;if(size>cap+1)throw error(line+1,'record exceeds byte limit');if(p.length)parts.push(p.slice())}
  function take(terminated){
    if(++line>maxRecords)throw error(line,'record count limit')
    const bytes=new Uint8Array(size);let at=0;for(const p of parts){bytes.set(p,at);at+=p.length}
    parts=[];size=0
    let end=bytes.length;if(terminated&&end&&bytes[end-1]===13)end--
    if(end>cap)throw error(line,'record exceeds byte limit')
    let s;try{s=decoder.decode(bytes.subarray(0,end))}catch{throw error(line,'invalid UTF-8')}
    return parseNqonlRecord(s,{line,maxLineBytes:cap})
  }
  for await(const chunk of chunks){
    if(!(chunk instanceof Uint8Array))throw new TypeError('NQONL requires byte chunks')
    let at=0;for(let i=0;i<chunk.length;i++)if(chunk[i]===10){append(chunk.subarray(at,i));yield take(true);at=i+1}
    append(chunk.subarray(at))
  }
  if(size)yield take(false)
}
export async function* writeNqonl(records,options={}){
  for await(const record of records)yield encoder.encode(stringifyNqonlRecord(record,options)+'\n')
}
