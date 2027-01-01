#!/usr/bin/env python3
"""Real AArch64 division/remainder traps must match native x64 behavior."""
import os
import pathlib
import resource
import signal
import subprocess
import sys
import tempfile
root=pathlib.Path(__file__).resolve().parents[1]
compiler=pathlib.Path(sys.argv[1]).resolve()
def disable_core():
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    src=d/"case.noqeri"; obj=d/"case.o"; exe=d/"case"
    host=d/"host.c"
    host.write_text("""#include <stdint.h>
#include <stdlib.h>
int64_t host_l(void){return strtoll(getenv("NQ_L"),NULL,10);}
int64_t host_r(void){return strtoll(getenv("NQ_R"),NULL,10);}
""")
    for typ,op,num,den,want in [
        ("i64","/",97,0,None),("i64","%",97,0,None),
        ("u64","/",97,0,None),("u64","%",97,0,None),
        ("i64","/",-(1<<63),-1,None),("i64","%",-(1<<63),-1,None),
        ("i64","/",-97,3,-32),("i64","%",-97,3,-1),
        ("u64","/",-1,3,6148914691236517205),("u64","%",-1,3,0),
    ]:
        src.write_text(f'''@abi("C") extern function host_l(): i64
@abi("C") extern function host_r(): i64
function calc(): {typ} {{
 let a: {typ} = host_l() as {typ}
 let b: {typ} = host_r() as {typ}
 return a {op} b
}}
print(calc() as i64)
''')
        subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],check=True,timeout=60)
        subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
        result=subprocess.run(["qemu-aarch64",str(exe)],env=dict(os.environ,NQ_L=str(num),NQ_R=str(den)),capture_output=True,text=True,preexec_fn=disable_core,timeout=20)
        if want is None:
            assert result.returncode==-signal.SIGFPE and not result.stdout,(typ,op,num,den,result)
        else:
            assert result.returncode==0 and int(result.stdout)==want,(typ,op,num,den,result,want)
        print("PASS ARM64 arithmetic",typ,op,num,den,result.returncode)
    # An unused result cannot erase an observable arithmetic trap.
    src.write_text("""@abi("C") extern function host_l(): i64
@abi("C") extern function host_r(): i64
function calc(): int { let ignored: i64 = host_l()/host_r() return 42 }
print(calc())
""")
    subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],check=True,timeout=60)
    subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
    result=subprocess.run(["qemu-aarch64",str(exe)],env=dict(os.environ,NQ_L="97",NQ_R="0"),capture_output=True,preexec_fn=disable_core,timeout=20)
    assert result.returncode==-signal.SIGFPE and not result.stdout,result
    print("PASS ARM64 unused divide still traps")
    src.write_text("function test(a: float,b: float): float { return a+b }\n")
    obj.unlink(missing_ok=True)
    r=subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],capture_output=True,text=True,timeout=30)
    assert r.returncode!=0 and not obj.exists(),r
    print("PASS unsupported ARM64 floating ABI fails closed")
