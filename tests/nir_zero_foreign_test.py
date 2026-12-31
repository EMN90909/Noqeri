#!/usr/bin/env python3
"""An external zero-argument call must execute, never become a zero initializer."""
import pathlib, subprocess, tempfile, argparse
p=argparse.ArgumentParser()
p.add_argument("compiler")
p.add_argument("--clang")
p.add_argument("--lite",action="store_true")
a=p.parse_args()
c=pathlib.Path(a.compiler).resolve()
root=pathlib.Path(__file__).resolve().parents[1]
source="""@abi("C") extern function external_value(): int
function test(): int { let x: int return external_value()+x }
print(test())
"""
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"test.noqeri";src.write_text(source);mock=d/"mock.c";mock.write_text("#include <stdint.h>\nint64_t external_value(void){return 42;}\n");exe=d/"app";obj=d/"test.o"
 subprocess.run([str(c),"compile",str(src),str(obj)],check=True,timeout=45)
 subprocess.run(["cc","-O2","-no-pie",str(root/"Runtime/native/selfhost_app_rt.c"),str(mock),str(obj),"-o",str(exe)],check=True,timeout=45)
 assert subprocess.check_output([str(exe)],text=True,timeout=10).strip()=="42"
 print("PASS native external zero-argument call and typed scalar initialization")
 if not a.lite:
    emitted=d/"out.c"
    subprocess.run([str(c),"emit-c",str(src),str(emitted)],check=True,timeout=45)
    subprocess.run(["cc","-std=c11","-O2","-Werror",str(emitted),str(mock),"-o",str(exe)],check=True,timeout=45)
    assert subprocess.check_output([str(exe)],text=True,timeout=10).strip()=="42"
    print("PASS C11 external zero-argument call and typed scalar initialization")
    if a.clang:
        ll=d/"out.ll"
        subprocess.run([str(c),"compile-llvm",str(src),str(ll)],check=True,timeout=45)
        subprocess.run([a.clang,"-O2",str(ll),str(root/"tests/nir_platform_runtime.c"),str(mock),"-o",str(exe)],check=True,timeout=45)
        assert subprocess.check_output([str(exe)],text=True,timeout=10).strip()=="42"
        print("PASS LLVM external zero-argument call and typed scalar initialization")
