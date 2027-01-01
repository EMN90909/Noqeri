#!/usr/bin/env python3
"""Run both Noqeri and real C integer/pointer calls across AAPCS64 stack slots."""
import pathlib
import subprocess
import sys
import tempfile

root=pathlib.Path(__file__).resolve().parents[1]
compiler=pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    src,obj,host,exe=(d/x for x in ("stack.noqeri","stack.o","host.c","stack"))
    runtime=root/"Runtime/native/selfhost_app_rt.c"
    for n in (8,9,10,13,16,32,64):
        params=", ".join(f"a{i}: i64" for i in range(n))
        cparams=", ".join(f"int64_t a{i}" for i in range(n))
        expr=" + ".join(f"a{i}*{i+1}" for i in range(n))
        args=", ".join(f"{(-1)**i*(i+2)}" for i in range(n))
        expected=sum((-1)**i*(i+2)*(i+1) for i in range(n))
        src.write_text(f'''@abi("C") extern function foreign_sum({params}): i64
@abi("C") extern function call_back(): i64
export function internal_sum({params}): i64 {{ return {expr} }}
function exercise(): i64 {{
 let s: i64 = 0
 let i: int = 0
 while i < 20 {{
   s = s + internal_sum({args}) + foreign_sum({args}) + call_back()
   i = i + 1
 }}
 return s
}}
print(exercise())
''')
        host.write_text(f'''#include <stdint.h>
extern int64_t internal_sum({cparams});
int64_t foreign_sum({cparams}) {{ return {expr}; }}
int64_t call_back(void) {{ return internal_sum({args}); }}
''')
        subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],check=True,timeout=60)
        subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(runtime),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
        actual=subprocess.check_output(["qemu-aarch64",str(exe)],text=True,timeout=30).strip()
        assert int(actual)==60*expected,(n,actual,60*expected)
        print("PASS AAPCS64 Noqeri/C/callback, repeated calls",n)
    src.write_text('''// @tib(own=borrowed)
@abi("C") extern function lastptr(a0:i64,a1:i64,a2:i64,a3:i64,a4:i64,a5:i64,a6:i64,a7:i64,p:*i64): i64
function exercise(): i64 {
 let x: i64 = 42
 return lastptr(1,2,3,4,5,6,7,8,&x)
}
print(exercise())
''')
    host.write_text('#include <stdint.h>\nint64_t lastptr(int64_t a,int64_t b,int64_t c,int64_t d,int64_t e,int64_t f,int64_t g,int64_t h,int64_t*p){return a+b+c+d+e+f+g+h+*p;}')
    subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],check=True,timeout=60)
    subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(runtime),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
    assert subprocess.check_output(["qemu-aarch64",str(exe)],text=True,timeout=30).strip()=="78"
    print("PASS AAPCS64 ninth argument borrowed pointer")
    # The emitter's bounded call workspace must fail closed at 65 arguments.
    too_many=", ".join(f"a{i}: i64" for i in range(65))
    args=", ".join("1" for _ in range(65))
    src.write_text(f"function many({too_many}): i64 {{ return a64 }}\nprint(many({args}))\n")
    obj.unlink(missing_ok=True)
    r=subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],capture_output=True,timeout=60)
    assert r.returncode!=0 and not obj.exists(),r
    print("PASS bounded 65-argument call rejected without artifact")
