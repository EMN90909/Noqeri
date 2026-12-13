"""Exercise the generated production bundle, lazy routes, state, and CSS in Chromium."""
import json
import os
import subprocess
import tempfile
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from playwright.sync_api import sync_playwright

ROOT=Path(__file__).resolve().parents[1]
SOURCE='''let count = 0
route "/" { main { h1 class: "nq-title" { "Home" } button id: "inc" on.click { count = count + 1 } { "Clicks: " + count } a href: "/about" id: "about" { "About" } } }
route "/about" { main { h1 class: "nq-title" { "Details" } p id: "value" { count } a href: "/" id: "home" { "Home" } } }
'''
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp);src=root/"src";dist=root/"dist";src.mkdir()
    (src/"main.noqeri").write_text(SOURCE)
    subprocess.run(["node",str(ROOT/"Runtime/web-project.mjs"),str(src),str(dist)],check=True,
      env={**os.environ,"NOQERI_WEB_CRITICAL_CSS":"1"})
    meta=json.loads((dist/"__noqeri/bundle-meta.json").read_text())
    route2=[name for name,info in meta["outputs"].items() if info.get("entryPoint","").endswith("__noqeri_route_1.mjs")]
    assert len(route2)==1,meta
    html=(dist/"index.html").read_text()
    assert "data-noqeri-static=" in html and "data-noqeri-deferred-style" in html
    server=ThreadingHTTPServer(("127.0.0.1",0),partial(SimpleHTTPRequestHandler,directory=str(dist)))
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        with sync_playwright() as playwright:
            browser=playwright.chromium.launch()
            page=browser.new_page()
            errors=[];requests=[]
            page.on("pageerror",lambda error:errors.append(str(error)))
            page.on("request",lambda req:requests.append(req.url))
            base=f"http://127.0.0.1:{server.server_port}"
            page.goto(base+"/")
            page.wait_for_selector('#app[data-noqeri-hydrated="true"]')
            page.locator("#inc").click()
            page.locator("#inc").filter(has_text="Clicks: 1").wait_for(timeout=5000)
            assert not any(url.endswith("/"+route2[0]) for url in requests),requests
            page.locator("#about").click()
            page.locator("#value").filter(has_text="1").wait_for(timeout=5000)
            assert any(url.endswith("/"+route2[0]) for url in requests),requests
            page.locator("#home").click()
            page.locator("#inc").filter(has_text="Clicks: 1").wait_for(timeout=5000)
            page.wait_for_function("document.querySelector('[data-noqeri-deferred-style]').media==='all'")
            assert not errors,errors
            browser.close()
    finally:
        server.shutdown()
print("PASS: production browser route splitting, live state and deferred theme CSS")
