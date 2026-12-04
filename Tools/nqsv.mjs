#!/usr/bin/env node
import {createReadStream} from 'node:fs'
import {readNqsv} from '../Runtime/nqsv.mjs'
import {once} from 'node:events'
const [mode,file]=process.argv.slice(2)
try{if(!['check','to-jsonl'].includes(mode)||!file)throw Error('usage: node Tools/nqsv.mjs check|to-jsonl FILE');let n=0;for await(const r of readNqsv(file==='-'?process.stdin:createReadStream(file))){n++;if(mode==='to-jsonl'&&!process.stdout.write(JSON.stringify(r)+'\n'))await once(process.stdout,'drain')}if(mode==='check')console.log('valid NQSV: '+n+' rows')}catch(e){console.error(e.message);process.exitCode=1}
