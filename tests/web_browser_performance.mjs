// Browser-only CI tooling; no JavaScript is shipped with the application.
import { chromium } from 'playwright';
import { spawnSync } from 'node:child_process';
import { readFileSync, mkdirSync } from 'node:fs';
import { resolve } from 'node:path';
import assert from 'node:assert/strict';
const base = process.argv[2];
const out = resolve(process.argv[3] || 'web-performance-reports');
mkdirSync(out,{recursive:true});
for (const [profile,min] of [['mobile',.90],['desktop',.95]]) {
  const file=resolve(out,profile+'.json');
  const args=[base+'/', '--only-categories=performance','--output=json','--output-path='+file,'--quiet','--chrome-flags=--headless --no-sandbox --disable-dev-shm-usage'];
  if(profile==='desktop')args.push('--preset=desktop');
  const result=spawnSync('node_modules/.bin/lighthouse',args,{env:{...process.env,CHROME_PATH:chromium.executablePath()},stdio:'inherit',timeout:180000});
  assert.equal(result.status,0,'Lighthouse execution failed');
  const report=JSON.parse(readFileSync(file,'utf8'));
  const score=report.categories.performance.score;
  const lcp=report.audits['largest-contentful-paint'].numericValue;
  const cls=report.audits['cumulative-layout-shift'].numericValue;
  console.log(JSON.stringify({profile,score,lcp_ms:lcp,cls}));
  assert(score>=min,profile+' Lighthouse score below budget');
  assert(lcp<=2500,profile+' LCP above budget');
  assert(cls<=.1,profile+' CLS above budget');
}
const browser=await chromium.launch({headless:true});
try {
  const page=await browser.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true});
  await page.addInitScript(()=>{
    window.__events=[];
    if(PerformanceObserver.supportedEntryTypes.includes('event')){
      new PerformanceObserver(list=>{
        for(const e of list.getEntries()) if(e.interactionId)window.__events.push(e.duration);
      }).observe({type:'event',buffered:true,durationThreshold:16});
    }
  });
  await page.goto(base+'/about',{waitUntil:'load'});
  await page.goto(base+'/',{waitUntil:'load'});
  for(let i=0;i<12;i++){
    await page.locator('summary').click();
    await page.waitForTimeout(60);
  }
  const interaction=await page.evaluate(()=>({supported:PerformanceObserver.supportedEntryTypes.includes('event'),max:Math.max(0,...window.__events)}));
  assert(interaction.supported,'Event Timing unavailable');
  // Entries below the 16ms observer threshold are not reported.
  const labInteraction=Math.max(16,interaction.max);
  assert(labInteraction<=200,'lab interaction exceeds 200ms');
  const navigation=[];
  for(let i=0;i<10;i++){
    const target=i%2===0?'/about':'/';
    await Promise.all([page.waitForURL(base+target,{waitUntil:'domcontentloaded'}),page.locator('a[href="'+target+'"]').click()]);
    await page.waitForLoadState('load');
    const m=await page.evaluate(()=>{const n=performance.getEntriesByType('navigation')[0];return {ms:n.domContentLoadedEventEnd,transfer:n.transferSize};});
    assert.equal(m.transfer,0,'navigation was not served from browser cache');
    navigation.push(m.ms);
  }
  const p95=navigation.sort((a,b)=>a-b)[Math.ceil(.95*navigation.length)-1];
  console.log(JSON.stringify({lab_event_timing_upper_ms:labInteraction,cached_navigation_p95_ms:p95,samples:navigation.length}));
  assert(p95<100,'cached navigation p95 exceeds 100ms');
}finally{await browser.close();}
