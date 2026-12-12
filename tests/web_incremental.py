#!/usr/bin/env python3
"""Verify unchanged static output and reuse of the separate engine translation unit."""
import json, os, pathlib, subprocess, sys, tempfile, time
web=pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    p=pathlib.Path(tmp);root=p/"source";root.mkdir();output=p/"dist"
    src=root/"main.noqeri"
    src.write_text('route "/" { h1 { "Hello" } }\n')
    def run(*args,env=None):
        t=time.perf_counter()
        r=subprocess.run([str(web),*map(str,args)],capture_output=True,text=True,timeout=600,env=env)
        assert r.returncode==0,(r.stdout,r.stderr)
        return (time.perf_counter()-t)*1000,r.stderr
    run("build",root,output)
    html=output/"index.html";stamp=html.stat().st_mtime_ns
    run("build",root,output)
    assert html.stat().st_mtime_ns==stamp
    env=os.environ.copy();env["CCACHE_DIR"]=str(p/"ccache");env["CCACHE_COMPILERCHECK"]="content"
    env["CCACHE_STATSLOG"]=str(p/"cache.log")
    target=p/"app"
    cold,coldlog=run("compile",root,target,"--dev","--time-passes",env=env)
    assert target.is_file() and "web_engine_cache=ccache" in coldlog,coldlog
    src.write_text('route "/" { h1 { "Changed" } }\n')
    warm,warmlog=run("compile",root,target,"--dev","--time-passes",env=env)
    stats=(p/"cache.log").read_text()
    assert "direct_cache_hit" in stats or "preprocessed_cache_hit" in stats,stats
    assert "web_engine_compile=" in warmlog and "web_app_compile=" in warmlog
    # The standalone output must actually execute, not merely link.
    invalid=subprocess.run([str(target),"not-a-port"],capture_output=True,text=True,timeout=10)
    assert invalid.returncode!=0 and "invalid port" in invalid.stderr
    run("build",root,output)
    assert "Changed" in html.read_text()
    print(json.dumps({"web_cold_ms":cold,"web_view_edit_ms":warm,"engine_cache_hit":True}))
    print(coldlog,warmlog)
print("PASS: stable static output, cached engine and regenerated application")
