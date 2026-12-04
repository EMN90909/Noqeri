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

// The extended profile is selected only by an initial @schema directive.
const namePattern=/^[A-Za-z_][A-Za-z0-9_-]*$/
const integerPattern=/^-?(?:0|[1-9]\d*)$/
const floatPattern=/^-?(?:0|[1-9]\d*)(?:\.\d+)?(?:[eE][+-]?\d+)?$/
const intRanges={u8:[0,255],u16:[0,65535],u32:[0,4294967295],i8:[-128,127],i16:[-32768,32767],i32:[-2147483648,2147483647]}
const types=new Set(['str','bool','f32','f64',...Object.keys(intRanges)])
const encoder=new TextEncoder()
const decoder=new TextDecoder('utf-8',{fatal:true,ignoreBOM:true})
function tokens(s){
  if(/[\r\n\ufeff]/.test(s))throw Error('invalid NQSV line')
  const out=[]
  let i=0
  while(i<s.length){
    if(/[ \t]/.test(s[i])){i++;continue}
    const start=i
    if(s[i]==='"'){
      i++;let closed=false
      while(i<s.length){const c=s[i++];if(c==='\\'){i++;continue}if(c==='"'){closed=true;break}}
      if(!closed)throw Error('unterminated NQSV string')
    }else{
      while(i<s.length&&!/[ \t]/.test(s[i]))i++
      if(s.slice(start,i).includes('"'))throw Error('invalid NQSV token')
    }
    if(i<s.length&&!/[ \t]/.test(s[i]))throw Error('NQSV tokens require whitespace')
    out.push(s.slice(start,i))
  }
  return out
}
function literal(token,col){
  const row=parseNqsvRow(token)
  if(row.length!==1)throw Error('expected one NQSV scalar')
  const v=row[0],type=col.type
  if(v===null&&col.nullable)return null
  if(type==='str'&&typeof v==='string')return v
  if(type==='bool'){
    if(token==='1'||token==='true')return true
    if(token==='0'||token==='false')return false
  }
  if(Object.hasOwn(intRanges,type)&&integerPattern.test(token)){
    const [lo,hi]=intRanges[type]
    if(Number.isSafeInteger(v)&&v>=lo&&v<=hi)return v
  }
  if((type==='f32'||type==='f64')&&floatPattern.test(token)&&typeof v==='number'){
    const value=type==='f32'?Math.fround(v):v
    if(Number.isFinite(value))return value
  }
  throw Error('NQSV invalid '+type+' value for '+col.name)
}
function limits({maxLineBytes=1048574,maxRecords=Number.MAX_SAFE_INTEGER,maxMetadataBytes=8*1024*1024}={}){
  if(!Number.isSafeInteger(maxLineBytes)||maxLineBytes<1||maxLineBytes>1048574||!Number.isSafeInteger(maxRecords)||maxRecords<0||!Number.isSafeInteger(maxMetadataBytes)||maxMetadataBytes<1)throw Error('invalid NQSV limits')
  return {maxLineBytes,maxRecords,maxMetadataBytes}
}
class Reader {
  constructor(opts){this.opts=opts;this.header=null;this.columns=null;this.byName=new Map();this.previous=null;this.n=0;this.started=false;this.metadataBytes=0}
  metadata(s){this.metadataBytes+=encoder.encode(s).length+1;if(this.metadataBytes>this.opts.maxMetadataBytes)throw Error('NQSV metadata limit')}
  column(name){const col=this.byName.get(name);if(!col)throw Error('unknown NQSV column '+name);return col}
  consume(s){
    if(!this.header){
      if(/^@schema(?:[ \t]|$)/.test(s)){
        this.metadata(s)
        const fields=tokens(s).slice(1)
        if(!fields.length||fields.length>4096)throw Error('invalid NQSV schema width')
        this.columns=fields.map(field=>{
          const m=/^([A-Za-z_][A-Za-z0-9_-]*):([a-z0-9]+)(\?)?$/.exec(field)
          if(!m||!types.has(m[2])||!namePattern.test(m[1])||this.byName.has(m[1]))throw Error('invalid or duplicate NQSV schema field '+field)
          const col={name:m[1],type:m[2],nullable:!!m[3],inherit:false,delta:false,dict:null,hasDefault:false}
          this.byName.set(col.name,col);return col
        })
        this.header=this.columns.map(c=>c.name);return null
      }
      const row=parseNqsvRow(s)
      if(!row.every(x=>typeof x==='string'&&x.length)||new Set(row).size!==row.length)throw Error('NQSV header must have unique nonempty string names')
      this.header=row;return null
    }
    if(!this.columns){
      const row=parseNqsvRow(s)
      if(++this.n>this.opts.maxRecords||row.length!==this.header.length)throw Error('NQSV row count or width mismatch')
      return Object.fromEntries(this.header.map((k,i)=>[k,row[i]]))
    }
    if(/^[ \t]*$/.test(s))return null
    const t=tokens(s)
    if(t[0].startsWith('@')){
      const [op,...args]=t
      if(op==='@block'){
        if(args.length)throw Error('invalid NQSV block checkpoint')
        this.started=true;this.previous=null;return null
      }
      if(this.started)throw Error('NQSV metadata after data')
      this.metadata(s)
      if(op==='@inherit'||op==='@delta'){
        if(!args.length)throw Error('missing NQSV directive columns')
        for(const name of args){
          const col=this.column(name),key=op.slice(1)
          if(col[key]||(key==='delta'&&!Object.hasOwn(intRanges,col.type)))throw Error('invalid NQSV '+key+' column '+name)
          col[key]=true
        }
      }else if(op==='@default'){
        if(args.length!==2)throw Error('invalid NQSV default')
        const col=this.column(args[0]);if(col.hasDefault)throw Error('duplicate NQSV default')
        col.defaultValue=literal(args[1],col);col.hasDefault=true
      }else if(op==='@dict'){
        if(args.length<2)throw Error('empty NQSV dictionary')
        const col=this.column(args[0]);if(col.type!=='str'||col.dict)throw Error('invalid NQSV dictionary column')
        col.dict=args.slice(1).map(x=>literal(x,col))
        if(col.dict.some(x=>typeof x!=='string')||new Set(col.dict).size!==col.dict.length)throw Error('invalid or duplicate NQSV dictionary value')
      }else throw Error('unknown NQSV directive '+op)
      return null
    }
    this.started=true
    if(t.length>this.columns.length||++this.n>this.opts.maxRecords)throw Error('NQSV row count or width mismatch')
    const row=this.columns.map((col,i)=>{
      const token=t[i]
      if(token===undefined||token==='~'){
        if(col.inherit&&this.previous!==null)return this.previous[i]
        if(col.hasDefault)return col.defaultValue
        throw Error('missing NQSV value for '+col.name)
      }
      if(col.dict&&/^\$(?:0|[1-9]\d*)$/.test(token)){
        const k=Number(token.slice(1))
        if(!Number.isSafeInteger(k)||k>=col.dict.length)throw Error('NQSV dictionary index out of range')
        return col.dict[k]
      }
      if(col.delta&&/^~[+-](?:0|[1-9]\d*)$/.test(token)){
        const prev=this.previous?.[i],d=Number(token.slice(1))
        if(!Number.isSafeInteger(prev)||!Number.isSafeInteger(d)||!Number.isSafeInteger(prev+d))throw Error('NQSV delta requires an integer base')
        return literal(String(prev+d),col)
      }
      return literal(token,col)
    })
    this.previous=row
    return Object.fromEntries(this.header.map((k,i)=>[k,row[i]]))
  }
  finish(){if(!this.header)throw Error('NQSV header required')}
  // Metadata is immutable once data begins; only the preceding row is stateful.
  fork(){const r=new Reader(this.opts);Object.assign(r,this);return r}
}
function decodeLine(bytes,terminated,cap){
  let end=bytes.length
  if(terminated&&end&&bytes[end-1]===13)end--
  if(end>cap)throw Error('NQSV line too large')
  return decoder.decode(bytes.subarray(0,end))
}
export async function* readNqsv(chunks,options={}){
  const opts=limits(options),reader=new Reader(opts)
  let parts=[],size=0
  function append(p){size+=p.length;if(size>opts.maxLineBytes+1)throw Error('NQSV line too large');if(p.length)parts.push(p.slice())}
  function take(terminated){const b=new Uint8Array(size);let i=0;for(const p of parts){b.set(p,i);i+=p.length}size=0;parts=[];return reader.consume(decodeLine(b,terminated,opts.maxLineBytes))}
  for await(const chunk of chunks){
    if(!(chunk instanceof Uint8Array))throw Error('NQSV requires byte chunks')
    let at=0
    for(let i=0;i<chunk.length;i++)if(chunk[i]===10){append(chunk.subarray(at,i));const r=take(true);if(r)yield r;at=i+1}
    append(chunk.subarray(at))
  }
  if(size){const r=take(false);if(r)yield r}
  reader.finish()
}
function lineAt(bytes,at,cap){
  const lf=bytes.indexOf(10,at),end=lf<0?bytes.length:lf
  if(end-at>cap+1)throw Error('NQSV line too large')
  return {text:decodeLine(bytes.subarray(at,end),lf>=0,cap),next:lf<0?end:end+1}
}
// Opt-in in-memory byte index. Store only periodic decoder states, not every row.
// Explicit @block boundaries reset inheritance/delta and can be decoded independently.
export function createNqsvIndex(input,{stride=128,...options}={}){
  if(!(input instanceof Uint8Array)||!Number.isSafeInteger(stride)||stride<1)throw Error('invalid NQSV index options')
  const bytes=Uint8Array.from(input),opts=limits(options),reader=new Reader(opts)
  const points=[],blocks=[]
  let at=0,block=null
  while(at<bytes.length){
    const line=lineAt(bytes,at,opts.maxLineBytes),before=reader.fork()
    const isBlock=!!reader.columns&&/^[ \t]*@block[ \t]*$/.test(line.text)
    const result=reader.consume(line.text)
    if(isBlock){
      if(block)block.end=at
      block={start:line.next,end:bytes.length,first:reader.n,state:reader.fork()}
      blocks.push(block)
    }
    if(result){
      if(!block){block={start:at,end:bytes.length,first:before.n,state:before};blocks.push(block)}
      if(before.n%stride===0||before.n===block.first)points.push({at,row:before.n,state:before})
    }
    at=line.next
  }
  reader.finish()
  const count=reader.n
  function* scan(start,end,state){
    const r=state.fork()
    for(let p=start;p<end;){const line=lineAt(bytes,p,opts.maxLineBytes);p=line.next;const value=r.consume(line.text);if(value)yield value}
  }
  return Object.freeze({
    rowCount:count,blockCount:blocks.length,
    row(i){
      if(!Number.isSafeInteger(i)||i<0||i>=count)throw RangeError('NQSV row index out of range')
      let lo=0,hi=points.length
      while(lo+1<hi){const mid=Math.floor((lo+hi)/2);if(points[mid].row<=i)lo=mid;else hi=mid}
      const p=points[lo];let n=p.row
      for(const value of scan(p.at,bytes.length,p.state))if(n++===i)return value
      throw Error('NQSV index invariant')
    },
    block(i){
      if(!Number.isSafeInteger(i)||i<0||i>=blocks.length)throw RangeError('NQSV block index out of range')
      const b=blocks[i];return scan(b.start,b.end,b.state)
    }
  })
}
