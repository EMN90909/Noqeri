#!/usr/bin/env python3
"""Exercise real incremental check invalidation and measure frontend latency."""
import json, os, pathlib, subprocess, sys, tempfile, time
nq=pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    p=pathlib.Path(tmp)
    # A shared dependency plus a broad import fan-out exercises graph resolution.
    shared=p/"shared.noqeri"
    shared.write_text("function shared(): int { return 7 }\n")
    names=[]
    for i in range(100):
        name=f"mod{i}"
        names.append(name)
        (p/(name+".noqeri")).write_text(f'import "./shared.noqeri"\nfunction {name}(): int {{ return shared() + {i} }}\n')
    root=p/"main.noqeri"
    root.write_text("".join(f'import "./{n}.noqeri"\n' for n in names)+"print(mod0())\n")
    def once(*args):
        t=time.perf_counter()
        r=subprocess.run([str(nq),"check",str(root),*args],capture_output=True,text=True,timeout=120)
        assert r.returncode==0,(r.stdout,r.stderr)
        return (time.perf_counter()-t)*1000,r.stderr
    cold,profile=once("--dev","--time-passes","-j","4")
    for backend in ("c","llvm"):
        for opt in ("-O0","-O3"):
            target=p/("app-"+backend+opt)
            start=time.perf_counter()
            built=subprocess.run([str(nq),"build-exe",str(root),str(target),"--dynamic","--backend="+backend,opt,"--time-passes"],capture_output=True,text=True,timeout=180)
            assert built.returncode==0,(built.stdout,built.stderr)
            assert backend+"_external_compile_link=" in built.stderr,built.stderr
            assert subprocess.check_output([str(target)],text=True,timeout=10).strip()=="7"
            print(json.dumps({"backend":backend,"optimization":opt,"wall_ms":(time.perf_counter()-start)*1000,"profile":built.stderr}))
    serial,serial_profile=once("--dev","--time-passes","--no-parallel")
    assert "parallel_parsed=0" in serial_profile
    assert "parallel_parsed=100" in profile,profile
    assert "modules_parse_resolve=" in profile and "optimize_skipped_o0" in profile
    # JSON-lines session: first result is immediate; a newline requests a new check.
    session=subprocess.Popen([str(nq),"check",str(root),"--dev","--session","--json"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True)
    try:
        def read():
            line=session.stdout.readline()
            assert line,"session exited unexpectedly"
            return json.loads(line)
        first=read()
        assert first["ok"] and first["modules"]==102 and not first["reused"],first
        def check():
            t=time.perf_counter();session.stdin.write("\n");session.stdin.flush()
            result=read();return result,(time.perf_counter()-t)*1000
        warm,ms=check()
        assert warm["ok"] and warm["reused"] and warm["parse_hits"]==102,warm
        stamp=shared.stat()
        shared.write_text("function shared(): int { return x }\n")
        os.utime(shared,ns=(stamp.st_atime_ns,stamp.st_mtime_ns))
        failed,_=check()
        assert not failed["ok"] and not failed["reused"] and failed["parse_misses"]==1,failed
        shared.write_text("function shared(): int { return 8 }\n")
        fixed,edit_ms=check()
        assert fixed["ok"] and not fixed["reused"] and fixed["parse_misses"]==1,fixed
        again,_=check()
        assert again["ok"] and again["reused"],again
        # Removing an import must invalidate the graph, never reuse old success.
        (p/"mod0.noqeri").unlink()
        deleted,_=check()
        assert not deleted["ok"] and not deleted["reused"],deleted
        print(json.dumps({"cold_check_ms":cold,"serial_cold_check_ms":serial,"warm_session_check_ms":ms,"dependency_edit_ms":edit_ms,"modules":102,"warm_parse_hits":warm["parse_hits"]}))
    finally:
        if session.poll() is None:
            session.stdin.write("quit\n");session.stdin.flush()
        session.wait(timeout=10)
print("PASS: content-based cache invalidation, repeated check reuse and missing imports")
