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
// Explicit storage values are never implicitly coerced to JS Number.
// Integer values are canonical decimal strings; floats are exact IEEE bits.
const intTypes=/^([iu])(4|8|16|32|64)$/
const floatWidths={f16:4,bf16:4,f32:8,f64:16}
export class NqonlTyped {
  constructor(type,value){
    if(typeof type!=='string'||typeof value!=='string')throw new TypeError('typed literal requires type and text')
    const m=intTypes.exec(type)
    if(m){
      if(!/^-?(?:0|[1-9]\d*|0x[0-9a-fA-F]+)$/.test(value)||value.length>24)throw new SyntaxError('invalid integer literal')
      const neg=value.startsWith('-'), n=neg?-BigInt(value.slice(1)):BigInt(value),bits=BigInt(m[2]), signed=m[1]==='i'
      const lo=signed?-(1n<<(bits-1n)):0n,hi=signed?(1n<<(bits-1n))-1n:(1n<<bits)-1n
      if(n<lo||n>hi)throw new RangeError('integer outside '+type)
      value=n.toString()
    }else if(Object.hasOwn(floatWidths,type)){
      if(!/^0x[0-9a-fA-F]+$/.test(value)||value.length!==floatWidths[type]+2)throw new SyntaxError('float literal requires exact IEEE bit width')
      value=value.toLowerCase()
    }else if(type==='bytes'){
      if(!/^(?:[0-9a-fA-F]{2})*$/.test(value))throw new SyntaxError('bytes require even hexadecimal digits')
      value=value.toLowerCase()
    }else throw new SyntaxError('unknown storage type '+type)
    this.type=type;this.value=value;Object.freeze(this)
  }
  toJSON(){return {$nqonl:this.type,value:this.value}}
  asBigInt(){if(!intTypes.test(this.type))throw new TypeError('not an integer');return BigInt(this.value)}
  asBytes(){if(this.type!=='bytes')throw new TypeError('not bytes');return Uint8Array.from(this.value.match(/../g)||[],x=>parseInt(x,16))}
}
export const typedNqonl=(type,value)=>new NqonlTyped(type,String(value))
class LineParser {
  constructor(s){this.s=s;this.i=0}
  ws(){while(this.i<this.s.length&&/\s/.test(this.s[this.i]))this.i++}
  peek(){return this.s[this.i]}
  quoted(){const start=this.i++;let escape=false;while(this.i<this.s.length){const c=this.s[this.i++];if(escape)escape=false;else if(c==='\\')escape=true;else if(c==='"')return parseNqonValue(this.s.slice(start,this.i))}throw new SyntaxError('unterminated string')}
  key(){this.ws();if(this.peek()==='"')return this.quoted();const m=/^[A-Za-z_][A-Za-z0-9_-]*/.exec(this.s.slice(this.i));if(!m)throw new SyntaxError('expected key');this.i+=m[0].length;return m[0]}
  object(depth,braced){
    if(depth>=NQONL_MAX_DEPTH)throw new RangeError('nesting limit')
    if(braced)this.i++
    const out=Object.create(null)
    for(;;){this.ws();if(braced&&this.peek()==='}'){this.i++;return out}if(this.i===this.s.length){if(braced)throw new SyntaxError('expected }');return out}
      const key=this.key();this.ws();let val
      if(this.peek()==='='){this.i++;val=this.value(depth+1)}
      else if(this.peek()==='{')val=this.object(depth+1,true)
      else throw new SyntaxError('expected = or { after key')
      if(Object.hasOwn(out,key))throw new SyntaxError('duplicate key '+key)
      out[key]=val;this.ws();if(this.peek()===',')this.i++
    }
  }
  value(depth){
    this.ws();const c=this.peek()
    if(c==='"')return this.quoted()
    if(c==='{')return this.object(depth,true)
    if(c==='['){
      if(depth>=NQONL_MAX_DEPTH)throw new RangeError('nesting limit')
      this.i++;const out=[]
      for(;;){this.ws();if(this.peek()===']'){this.i++;return out}if(this.i===this.s.length)throw new SyntaxError('expected ]');out.push(this.value(depth+1));this.ws();if(this.peek()===',')this.i++}
    }
    const tag=/^@([A-Za-z][A-Za-z0-9]*)\[/.exec(this.s.slice(this.i))
    if(tag){const start=this.i+tag[0].length,end=this.s.indexOf(']',start);if(end<0)throw new SyntaxError('unterminated storage literal');this.i=end+1;return new NqonlTyped(tag[1],this.s.slice(start,end))}
    const start=this.i;while(this.i<this.s.length&&!/[\s,\]=}{\[]/.test(this.peek()))this.i++
    if(this.i===start)throw new SyntaxError('expected value')
    return parseNqonValue(this.s.slice(start,this.i))
  }
  parse(){
    this.ws();const start=this.i;let implicit=false
    try{this.key();this.ws();implicit=this.peek()==='='||this.peek()==='{'}catch{}
    this.i=start
    const value=implicit?this.object(0,false):this.value(0)
    this.ws();if(this.i!==this.s.length)throw new SyntaxError('unexpected trailing input')
    return value
  }
}

function compact(v,depth=0,style='short'){
  if(v instanceof NqonlTyped){if(style==='legacy')throw new TypeError('typed values not supported by legacy syntax');return '@'+v.type+'['+v.value+']'}
  if(typeof v==='string')return str(v)
  if(typeof v==='number'){if(!Number.isFinite(v))throw new TypeError('nonfinite number');return String(v)}
  if(v===null||typeof v==='boolean')return String(v)
  if(depth>=NQONL_MAX_DEPTH)throw new RangeError('NQONL nesting limit')
  if(Array.isArray(v))return '['+Array.from(v,x=>compact(x,depth+1,style)).join(' ')+']'
  if(v&&typeof v==='object'&&(Object.getPrototypeOf(v)===null||Object.getPrototypeOf(v)===Object.prototype)){
    const fields=Object.entries(v).map(([k,x])=>{const key=ident.test(k)?k:quote(k),value=compact(x,depth+1,style);return style==='legacy'?key+' = '+value:key+(value.startsWith('{')?'':'=')+value}).join(' ')
    return style==='short'&&depth===0&&fields?fields:'{'+fields+'}'
  }
  throw new TypeError('unsupported NQONL value')
}
export function stringifyNqonlRecord(value,{maxLineBytes=NQONL_MAX_LINE_BYTES,style='short'}={}){
  if(!['short','legacy'].includes(style))throw new TypeError('unknown NQONL style');const s=compact(value,0,style);if(encoder.encode(s).length>limit(maxLineBytes))throw new RangeError('NQONL line too large');return s
}
export function parseNqonlRecord(text,{line=1,maxLineBytes=NQONL_MAX_LINE_BYTES}={}){
  if(typeof text!=='string')throw new TypeError('expected NQONL text')
  if(encoder.encode(text).length>limit(maxLineBytes))throw error(line,'record exceeds byte limit')
  scan(text,line)
  try{const v=new LineParser(text).parse();compact(v);return v}catch(e){throw error(line,e.message)}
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
