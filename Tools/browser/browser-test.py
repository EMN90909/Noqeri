"""Qualify the published browser compiler in real browser Web Workers."""
import functools, hashlib, http.server, json, pathlib, tarfile, threading, urllib.request, tempfile, time
from playwright.sync_api import sync_playwright
REV="a1f45c367a5f73f1187a1e24c98db5e90374d736"
SHA="0b406df8fe6083edf729303f55caf50553e0214ad8627dc889b25367878030af"
URL="https://github.com/EMN90909/Noqeri/releases/download/playground-wasm-"+REV[:12]+"/noqeri-browser.tar.gz"
WORKER="""let engine;
self.onmessage=async ({data})=>{
 try{
  if(data.type==='init'){
   const {default:create}=await import('./noqeri-browser.mjs');
   const module=await create({locateFile:name=>new URL(name,import.meta.url).href});
   engine=module.cwrap('noqeri_browser_execute','string',['string','number']);
   self.postMessage({type:'ready'});return;
  }
  self.postMessage({type:'result',id:data.id,result:JSON.parse(engine(data.source,data.operation==='run'?1:0))});
 }catch(error){self.postMessage({type:'error',message:String(error)});}
};
"""
HTML="""<!doctype html><meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="script-src 'self' 'wasm-unsafe-eval'; worker-src 'self'; object-src 'none'; base-uri 'none'"><script type="module" src="/client.mjs"></script><p>Browser compiler test</p>"""
CLIENT="""window.worker=new Worker('/worker.mjs',{type:'module'});window.messages=[];
worker.onmessage=({data})=>messages.push(data);worker.onerror=e=>messages.push({type:'error',message:e.message});worker.postMessage({type:'init'});"""
def wait_until(page, expression, arg=None, timeout=10):
    deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        if page.evaluate(expression,arg):return
        page.wait_for_timeout(50)
    raise AssertionError("Timed out: "+str(page.evaluate("()=>window.messages || []")))

with tempfile.TemporaryDirectory() as directory:
    root=pathlib.Path(directory)
    path=root/"release.tar.gz"
    with urllib.request.urlopen(URL,timeout=30) as response:path.write_bytes(response.read(8_000_001))
    assert hashlib.sha256(path.read_bytes()).hexdigest()==SHA
    with tarfile.open(path) as archive:
        for name in ("manifest.json","noqeri-browser.mjs","noqeri-browser.wasm"):
            member=archive.getmember(name);assert member.isfile()
            (root/name).write_bytes(archive.extractfile(member).read())
    manifest=json.loads((root/"manifest.json").read_text());assert manifest["revision"]==REV
    for name,digest in manifest["files"].items():assert hashlib.sha256((root/name).read_bytes()).hexdigest()==digest
    (root/"index.html").write_text(HTML);(root/"worker.mjs").write_text(WORKER);(root/"client.mjs").write_text(CLIENT)
    server=http.server.ThreadingHTTPServer(("127.0.0.1",0),functools.partial(http.server.SimpleHTTPRequestHandler,directory=root))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as p:
            for name in ("chromium","firefox","webkit"):
                browser=getattr(p,name).launch()
                page=browser.new_page()
                page.goto(f"http://127.0.0.1:{server.server_port}/")
                wait_until(page, "()=>Boolean(window.messages && messages.length)", timeout=20)
                assert page.evaluate("messages[0].type")=="ready",page.evaluate("messages")
                samples=[('function square(x: int): int {\n return x*x\n}\nprint(square(7))',0,"49\n"),('let broken: int = "bad"',2,None),('import "secret.noqeri"',2,None),('print(42)',0,"42\n")]
                for i,(source,code,stdout) in enumerate(samples,1):
                    page.evaluate("(d)=>worker.postMessage(d)",{"type":"execute","id":i,"source":source,"operation":"run"})
                    wait_until(page, "(id)=>messages.some(m=>m.id===id)", i, timeout=10)
                    result=page.evaluate("(id)=>messages.find(m=>m.id===id).result",i)
                    assert result["exitCode"]==code,(name,result)
                    if stdout is not None:assert result["stdout"]==stdout,(name,result)
                page.evaluate("worker.postMessage({type:'execute',id:99,source:'while true { }',operation:'run'})")
                page.wait_for_timeout(300)
                page.evaluate("worker.terminate()")
                assert page.locator("p").is_visible()
                print("PASS",name,"real WASM compiler, diagnostics, repeat runs, isolated worker termination")
                browser.close()
    finally:server.shutdown()
