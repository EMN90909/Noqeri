#!/usr/bin/env python3
"""Execute checked signed arithmetic and default wrapping on independent backends."""
import argparse
import os
import pathlib
import resource
import signal
import subprocess
import tempfile

p=argparse.ArgumentParser()
p.add_argument("compiler",type=pathlib.Path)
p.add_argument("--arm64",action="store_true")
p.add_argument("--clang")
p.add_argument("--lite",action="store_true")
args=p.parse_args()
compiler=args.compiler.resolve()
root=pathlib.Path(__file__).resolve().parents[1]
runtime=root/"Runtime/native/selfhost_app_rt.c"
def disable_core():resource.setrlimit(resource.RLIMIT_CORE,(0,0))
MIN=-(1<<63);MAX=(1<<63)-1
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td);src=d/"case.noqeri";host=d/"host.c"
    host.write_text("""#include <stdint.h>
#include <stdlib.h>
int64_t host_l(void){return strtoll(getenv("NQ_L"),NULL,10);}
int64_t host_r(void){return strtoll(getenv("NQ_R"),NULL,10);}
int64_t host_touch(void){extern int puts(const char*); puts("unexpected side effect");return 0;}
""")
    targets=["x64"]
    if not args.lite:targets+=["c11"]
    if args.arm64:targets+=["arm64"]
    if args.clang:targets+=["llvm"]
    def compile_for(target,checked):
        suffix={"x64":".o","arm64":".o","c11":".c","llvm":".ll"}[target]
        obj=d/(target+suffix);exe=d/(target+"-app")
        cmd={"x64":"compile","arm64":"compile-arm64","c11":"emit-c","llvm":"compile-llvm"}[target]
        subprocess.run([str(compiler),cmd]+(["--overflow"] if checked else [])+[str(src),str(obj)],check=True,timeout=90)
        if target=="x64":link=["cc","-O2","-no-pie",str(runtime),str(host),str(obj)]
        elif target=="arm64":link=["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(runtime),str(host),str(obj)]
        elif target=="c11":link=["cc","-std=c11","-O2","-fsanitize=undefined","-fno-sanitize-recover=all",str(obj),str(host)]
        else:link=[args.clang,"-O2","-Wno-override-module",str(obj),str(runtime),str(host)]
        subprocess.run(link+["-o",str(exe)],check=True,timeout=90)
        return (["qemu-aarch64"] if target=="arm64" else [])+[str(exe)]
    def check(run,a,b,expect,tag):
        r=subprocess.run(run,env=dict(os.environ,NQ_L=str(a),NQ_R=str(b)),capture_output=True,text=True,timeout=15,preexec_fn=disable_core)
        if expect is None:
            assert r.returncode==-signal.SIGFPE and not r.stdout,(tag,a,b,r)
        else:
            assert r.returncode==0 and r.stdout.strip()==str(expect),(tag,a,b,expect,r)
    def source(op,typ="i64",unused=False,marker=False):
        expr="-a" if op=="neg" else f"a {op} b"
        logic=f"let ignored: {typ} = {expr} return 42" if unused else f"return {expr}"
        src.write_text(("// @overflow(checked)\n" if marker else "")+f'''@abi("C") extern function host_l(): i64
@abi("C") extern function host_r(): i64
function calc(): {typ} {{
 let a: {typ} = host_l() as {typ}
 let b: {typ} = host_r() as {typ}
 {logic}
}}
print(calc() as i64)
''')
    cases={
      "+":[(MAX,1,None),(MIN,-1,None),(MAX,-1,MAX-1),(3,4,7)],
      "-":[(MIN,1,None),(MAX,-1,None),(MIN,-1,MIN+1),(3,4,-1)],
      "*":[(MAX,2,None),(MIN,-1,None),(MIN,1,MIN),(-7,-8,56),(0,MAX,0)],
      "neg":[(MIN,0,None),(MAX,0,-MAX),(-1,0,1)],
    }
    for target in targets:
        for op,vectors in cases.items():
            source(op)
            run=compile_for(target,True)
            for a,b,expect in vectors:check(run,a,b,expect,(target,op,"checked"))
        for typ,hi,lo in [("i8",127,-128),("i16",32767,-32768),("i32",2147483647,-2147483648)]:
            for op,a,b,good in [("+",hi,1,hi-1),("-",lo,1,lo+1),("*",hi,2,6),("neg",lo,0,7)]:
                source(op,typ)
                run=compile_for(target,True)
                check(run,a,b,None,(target,typ,op,"narrow"))
                # Actual in-range positive controls.
                check(run,3,2,5 if op=="+" else 1 if op=="-" else 6 if op=="*" else -3,(target,typ,op))
        # Narrow default is declared-width wrapping, including values
        # observed directly as a wider cast without an intervening store.
        for typ,hi,lo in [("i8",127,-128),("i16",32767,-32768),("i32",2147483647,-2147483648)]:
            for op,a,b,want in [("+",hi,1,lo),("-",lo,1,hi),("*",hi,2,-2),("neg",lo,0,lo),("/",lo,-1,lo),("%",lo,-1,0)]:
                source(op,typ)
                check(compile_for(target,False),a,b,want,(target,typ,op,"wrap"))
            for op in ("/","%"):
                source(op,typ)
                run=compile_for(target,True)
                check(run,lo,-1,None,(target,typ,op,"checked narrow div"))
                check(run,97,3,32 if op=="/" else 1,(target,typ,op,"checked narrow valid"))
        for typ,hi in [("u8",255),("u16",65535),("u32",4294967295)]:
            for op,a,b,want in [("+",hi,1,0),("-",0,1,hi),("*",hi,2,hi-1),("neg",1,0,hi)]:
                source(op,typ)
                check(compile_for(target,True),a,b,want,(target,typ,op,"unsigned wraps"))
        source("+","u64")
        check(compile_for(target,True),-1,1,0,(target,"u64 wraps"))
        source("+",unused=True,marker=True)
        run=compile_for(target,False)
        check(run,MAX,1,None,(target,"unused-marker"))
        check(run,2,3,42,(target,"unused-marker"))
        # Invalid arithmetic must not be moved past a subsequent host effect.
        src.write_text("""@abi("C") extern function host_l(): i64
@abi("C") extern function host_r(): i64
@abi("C") extern function host_touch(): i64
function calc():int { let ignored:i64 = host_l()+host_r() return host_touch() as int }
print(calc())
""")
        run=compile_for(target,True)
        check(run,MAX,1,None,(target,"effect after trap"))
        # Existing language default signed arithmetic is wrapping, and no
        # optimized C/LLVM overflow UB is permissible. Division errors trap.
        for op,a,b,expected in [("+",MAX,1,MIN),("-",MIN,1,MAX),("*",MAX,2,-2),("neg",MIN,0,MIN)]:
            source(op)
            run=compile_for(target,False)
            check(run,a,b,expected,(target,op,"default"))
        for typ,op in [("i64","/"),("i64","%"),("u64","/"),("u64","%")]:
            source(op,typ)
            run=compile_for(target,False)
            check(run,97,0,None,(target,typ,op,"zero"))
            if typ=="i64":check(run,MIN,-1,None,(target,typ,op,"signed-min"))
            check(run,97,3,32 if op=="/" else 1,(target,typ,op,"valid"))
        print("PASS",target,"checked add/sub/mul/neg, narrow overflow/wrapping, unused traps, guarded divide/mod")
    # Constant overflow must survive lowering/optimization; default result
    # remains wrapping and a dead branch must not trap.
    src.write_text("function main(): int { let x: i64 = 9223372036854775807 as i64 + 1 as i64 return 0 }\n")
    exe=d/"direct"
    subprocess.run([str(compiler),"build-exe","--overflow",str(src),"-o",str(exe)],check=True,timeout=90)
    r=subprocess.run([str(exe)],preexec_fn=disable_core,timeout=5)
    assert r.returncode==-signal.SIGFPE,r
    src.write_text("// @overflow(checked)\nfunction main(): int { if false { let x: i64 = 9223372036854775807 as i64 + 1 as i64 } return 42 }\n")
    subprocess.run([str(compiler),"build-exe","--overflow",str(src),"-o",str(exe)],check=True,timeout=90)
    assert subprocess.run([str(exe)],preexec_fn=disable_core,timeout=5).returncode==42
    for marker in ("// @overflow(nope)","// @overflow(checked)\n// @overflow(checked)"):
        src.write_text(marker+"\nfunction main(): int { return 0 }\n")
        r=subprocess.run([str(compiler),"check",str(src)],capture_output=True,timeout=60)
        assert r.returncode!=0,r
    print("PASS constant overflow, unreachable branch and strict directive")
    # A 32-bit hosted emitter must reject checked isize until its pointer-width
    # trap semantics have been qualified; fixed-width i64 remains available.
    if not args.lite:
        for cmd,suffix in (("emit-c",".c"),("compile-llvm",".ll")):
            obj=d/(cmd+suffix)
            src.write_text("function f(a:isize,b:isize):isize { return a+b }\nprint(f(1 as isize,2 as isize))\n")
            obj.unlink(missing_ok=True)
            r=subprocess.run([str(compiler),cmd,"--target=linux-32","--overflow",str(src),str(obj)],capture_output=True,timeout=60)
            assert r.returncode!=0 and not obj.exists(),(cmd,r)
            src.write_text("function f(a:i64,b:i64):i64 { return a+b }\nprint(f(1 as i64,2 as i64))\n")
            subprocess.run([str(compiler),cmd,"--target=linux-32","--overflow",str(src),str(obj)],check=True,timeout=60)
            assert obj.is_file(),cmd
        print("PASS 32-bit hosted checked isize fails closed; fixed i64 emits")
