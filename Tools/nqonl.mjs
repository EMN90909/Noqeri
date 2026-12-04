#!/usr/bin/env node
import {createReadStream} from 'node:fs'
import {readNqonl,writeNqonl} from '../Runtime/nqonl.mjs'
import {pipeline} from 'node:stream/promises'
const [command,file]=process.argv.slice(2)
try{
  if(!['check','to-jsonl','from-jsonl','format'].includes(command)||!file)throw Error('usage: node Tools/nqonl.mjs check|to-jsonl|from-jsonl|format FILE (output to stdout)')
  const input=file==='-'?process.stdin:createReadStream(file)
  if(command==='from-jsonl'){
    // JSONL framing shares UTF-8, LF/CRLF and bounded records; JSON.parse handles values.
    async function* jsonRecords(){
      let pending=Buffer.alloc(0),line=0
      for await(const chunk of input){let start=0;for(let i=0;i<chunk.length;i++)if(chunk[i]===10){const part=chunk.subarray(start,i);if(pending.length+part.length>1048577)throw Error('JSONL record too large');const b=Buffer.concat([pending,part]);pending=Buffer.alloc(0);start=i+1;yield parse(b,++line,true)}const part=chunk.subarray(start);if(pending.length+part.length>1048577)throw Error('JSONL record too large');pending=Buffer.concat([pending,part])}
      if(pending.length)yield parse(pending,++line,false)
    }
    function parse(b,line,terminated){if(terminated&&b.at(-1)===13)b=b.subarray(0,-1);if(b.length>1048576)throw Error('JSONL record too large');const s=new TextDecoder('utf-8',{fatal:true,ignoreBOM:true}).decode(b);try{return JSON.parse(s)}catch(e){throw Error('JSONL line '+line+': '+e.message)}}
    await pipeline(writeNqonl(jsonRecords()),process.stdout,{end:false})
  }else{
    const records=readNqonl(input)
    if(command==='check'){let count=0;for await(const v of records)count++;console.log('valid NQONL: '+count+' records')}
    else if(command==='format')await pipeline(writeNqonl(records),process.stdout,{end:false})
    else {async function* json(){for await(const v of records)yield JSON.stringify(v)+'\n'}await pipeline(json(),process.stdout,{end:false})}
  }
}catch(e){console.error('nqonl: '+e.message);process.exitCode=1}
