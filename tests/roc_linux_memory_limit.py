#!/usr/bin/env python3
"""Prove actual Linux x64 RLIMIT_AS enforcement, not only parser acceptance."""
import pathlib
import resource
import subprocess
import sys
import tempfile
import time

compiler=pathlib.Path(sys.argv[1]).resolve()
lite="--lite" in sys.argv[2:]
MiB=1024*1024
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    src=d/"limit.noqeri"
    exe=d/"limit"
    obj=d/"limit.o"
    def source(body, amount):
        src.write_text(f"// @roc(caps=none; memory_bytes={amount})\n"+body+"\n")
    def build():
        exe.unlink(missing_ok=True)
        subprocess.run([str(compiler),"build-exe",str(src),"-o",str(exe)],check=True,timeout=60)
    # check supported syntax, but refuse all output paths without the entry prelude.
    source("function main(): int { return 42 }",64*MiB)
    subprocess.run([str(compiler),"check",str(src)],check=True,timeout=30)
    for cmd in (("compile",) if lite else ("compile","compile-arm64","compile-llvm","emit-c")):
        obj.unlink(missing_ok=True)
        r=subprocess.run([str(compiler),cmd,str(src),str(obj)],capture_output=True,text=True,timeout=60)
        assert r.returncode!=0 and not obj.exists(),(cmd,r.returncode,r.stderr)
    build()
    assert subprocess.run([str(exe)],timeout=5).returncode==42
    for invalid in ("0","-1","9223372036854775808","1MiB","4095","4096; tasks=1","4096; memory_bytes=8192"):
        source("function main(): int { return 42 }",invalid)
        exe.unlink(missing_ok=True)
        r=subprocess.run([str(compiler),"build-exe",str(src),"-o",str(exe)],capture_output=True,text=True,timeout=60)
        assert r.returncode!=0 and not exe.exists(),(invalid,r.returncode,r.stderr)
    # Even the already mapped initial image must fit; the pre-entry probe
    # rejects a validly parsed but impossible one-page ceiling before user code.
    source("function main(): int { return 42 }",4096)
    build()
    assert subprocess.run([str(exe)],timeout=5).returncode==104
    # Inspect actual kernel state while the generated program is running.
    source("function main(): int { while true { } return 0 }",64*MiB)
    build()
    for inherited,expected in [(None,64*MiB),(32*MiB,32*MiB)]:
        def lower():
            if inherited is not None:
                resource.setrlimit(resource.RLIMIT_AS,(inherited,inherited))
        child=subprocess.Popen([str(exe)],preexec_fn=lower)
        try:
            deadline=time.monotonic()+3
            while time.monotonic()<deadline:
                if child.poll() is not None:
                    raise AssertionError(("unexpected child exit",child.returncode))
                limits=(pathlib.Path("/proc")/str(child.pid)/"limits").read_text()
                line=next(x for x in limits.splitlines() if x.startswith("Max address space"))
                if line.split()[3:5]==[str(expected),str(expected)]:
                    break
                time.sleep(.01)
            else:
                raise AssertionError((expected,line))
            print("PASS kernel enforced soft and hard address-space ceiling",expected)
        finally:
            child.kill()
            child.wait()
    # A real mapped allocation above the limit fails closed, while the same
    # workload fits a larger budget. This checks the emitted mmap error path.
    body="function main(): int { let a: [u8;16777216] a[0] = 42 as u8 return a[0] as int }"
    source(body,64*MiB)
    build()
    assert subprocess.run([str(exe)],timeout=10).returncode==42
    source(body,8*MiB)
    build()
    r=subprocess.run([str(exe)],timeout=10)
    assert r.returncode==137,("expected allocation error exit 137",r.returncode)
    print("PASS allocation within budget and controlled failure above budget")
