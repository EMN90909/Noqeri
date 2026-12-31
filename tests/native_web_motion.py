#!/usr/bin/env python3
"""Check native Noqeri Motion compilation without Node and fail-closed errors."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

web=Path(sys.argv[1]).resolve()
env=dict(os.environ,PATH="/without-node-or-npm")
with tempfile.TemporaryDirectory(prefix="noqeri-motion-") as temp:
    root=Path(temp)
    def run(source,command,index):
        project=root/("src-"+str(index))
        project.mkdir()
        (project/"main.noqeri").write_text(source)
        dest=root/("dist-"+str(index))
        cmd=[str(web),command,str(project),str(dest)]
        if command=="serve-app":
            cmd=[str(web),command,str(project),"18889",str(dest)+".nqkv"]
        result=subprocess.run(cmd,env=env,capture_output=True,text=True,timeout=30)
        return result,dest
    source=Path("examples/native_web_motion/main.noqeri").read_text()
    success,dest=run(source,"build-client","success")
    assert success.returncode==0,(success.stdout,success.stderr)
    js=(dest/"main.mjs").read_text()
    assert "__nq_createMotion(root" in js
    assert '"fromOpacity":0' in js
    assert '"trigger":"timeline"' in js
    assert '"offset":-100' in js
    assert 'steps:["hero","subtitle"]' in js
    assert "Noqeri Motion" in (dest/"index.html").read_text()
    assert "export function createMotion(" in (dest/"__noqeri/runtime.mjs").read_text()
    assert "@keyframes nq-motion-" not in (dest/"theme.css").read_text()
    static_source=source.split("      form on.submit {")[0]+"\n    }\n  }\n}\n" if "      form on.submit {" in source else source
    native,dest=run(static_source,"build","native")
    assert native.returncode==0,(native.stdout,native.stderr)
    native_html=(dest/"index.html").read_text()
    native_css=(dest/"theme.css").read_text()
    assert "<script" not in native_html.lower()
    assert "@keyframes nq-motion-hero" in native_css
    assert "animation-name:nq-motion-hero" in native_css
    assert "prefers-reduced-motion:reduce" in native_css
    serve_project=root/"src-serve";serve_project.mkdir()
    (serve_project/"main.noqeri").write_text(source)
    server=subprocess.Popen([str(web),"serve-app",str(serve_project),"18889",str(root/"motion.nqkv")],
                            env=env,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    try:
        assert server.poll() is None,server.stderr.read().decode()
    finally:
        server.terminate()
        try:server.communicate(timeout=3)
        except subprocess.TimeoutExpired:server.kill();server.communicate()
    invalid=[
        ('motion bad { target: "body" }\nview { p { "x" } }',"target"),
        ('motion bad { target: ".ok" duration: 30001 }\nview { p { "x" } }',"range"),
        ('motion bad { target: ".ok" offset: -50 }\nview { p { "x" } }',"offset"),
        ('motion bad { target: ".ok" trigger: "timeline" offset: -30001 }\ntimeline intro { bad }\nview { p { "x" } }',"range"),
        ('motion bad { target: ".ok" ease: "eval" }\nview { p { "x" } }',"easing"),
        ('motion bad { target: ".ok" opacity: 0 }\nview { p { "x" } }',"unsupported"),
        ('motion bad { target: ".a" target: ".b" }\nview { p { "x" } }',"duplicate"),
        ('motion bad { target: ".a" trigger: "timeline" }\nview { p { "x" } }',"timeline"),
        ('motion bad { target: ".a" }\ntimeline intro { absent }\nview { p { "x" } }',"unknown"),
        ('motion bad { target: ".a" }\ntimeline intro { bad }\nview { p { "x" } }',"trigger timeline"),
        ('motion bad { target: ".a" trigger: "timeline" }\ntimeline a { bad }\ntimeline b { bad }\nview { p { "x" } }',"multiple"),
        ('motion bad { target: ".a" duration: 1.5 }\nview { p { "x" } }',"expected identifier"),
    ]
    for i,(text,error) in enumerate(invalid):
        result,out=run(text,"build-client",i)
        assert result.returncode!=0 and error in result.stderr,(error,result.stderr)
        assert not (out/"index.html").exists()
print("PASS: motion native compiler, node-free browser artifacts, fail-closed parsing")
