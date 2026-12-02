// Optional browser qualification: node tests/browser_static_soft_e2e.mjs ./build/noqeri-web
import { chromium } from 'playwright';
import { spawn, execFileSync } from 'node:child_process';
import { mkdtempSync, mkdirSync, writeFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import assert from 'node:assert/strict';
import net from 'node:net';
const root = mkdtempSync(join(tmpdir(),'nq-soft-'));
let server, browser;
try {
  const source=join(root,'src'), dist=join(root,'dist');
  mkdirSync(source);
  writeFileSync(join(source,'main.noqeri'), 'route "/" { main { h1 { "Home" } a href: "/about" { "About" } } }\nroute "/about" { main { h1 { "About" } a href: "/" { "Home" } } }\n');
  const cli=resolve(process.argv[2]);
  execFileSync(cli,['build-soft',source,dist]);
  const socket=net.createServer();
  await new Promise(r=>socket.listen(0,'127.0.0.1',r));
  const port=socket.address().port;
  await new Promise(r=>socket.close(r));
  server=spawn(cli,['serve',dist,String(port)],{stdio:'ignore'});
  const base='http://127.0.0.1:'+port;
  let ready=false;
  for(let i=0;i<100;i++){try{if((await fetch(base)).ok){ready=true;break;}}catch{} await new Promise(r=>setTimeout(r,50));}
  assert.ok(ready,'preview server did not start');
  browser=await chromium.launch();
  const page=await browser.newPage({reducedMotion:'reduce'});
  await page.goto(base);
  await page.evaluate(()=>window.__sameDocumentProbe=42);
  await page.getByRole('link',{name:'About'}).click();
  await page.getByRole('heading',{name:'About'}).waitFor();
  assert.equal(await page.evaluate(()=>window.__sameDocumentProbe),42);
  assert.equal(new URL(page.url()).pathname.replace(/\/$/,''),'/about');
  await page.goBack();
  await page.getByRole('heading',{name:'Home'}).waitFor();
  assert.equal(await page.evaluate(()=>window.__sameDocumentProbe),42);
  await page.goForward();
  await page.getByRole('heading',{name:'About'}).waitFor();
  assert.equal(await page.evaluate(()=>window.__sameDocumentProbe),42);
  await page.reload();
  await page.getByRole('heading',{name:'About'}).waitFor();
  assert.equal(await page.evaluate(()=>window.__sameDocumentProbe),undefined);
  console.log('soft navigation and native history checks passed');
} finally {
  await browser?.close();
  if(server) server.kill();
  rmSync(root,{recursive:true,force:true});
}
