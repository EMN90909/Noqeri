#!/usr/bin/env python3
"""Execute real C-owned pointers and reject stack transfer/use-after-transfer."""
import pathlib, subprocess, tempfile, sys
compiler=pathlib.Path(sys.argv[1]).resolve()
arm64 = "--arm64" in sys.argv[2:]
repo=pathlib.Path(__file__).resolve().parents[1]
decls="""// @tib(ret=owned)
@abi("C") extern function make(): *int
// @tib(own=transferred)
@abi("C") extern function consume(p: *int): void
// @tib(own=borrowed)
@abi("C") extern function peek(p: *int): int
// @tib(own=borrowed,own=transferred)
@abi("C") extern function mixed(a: *int,p: *int): int
// @tib(own=borrowed,own=borrowed,ret=borrowed)
@abi("C") extern function choose(a: *int,b: *int): *int
"""
negative={
 "ambiguous-borrow-after-transfer":"function test(): int { let p: *int = make() let q: *int = make() let alias: *int = choose(p,q) consume(p) return peek(alias) }",
 "after-transfer":"function test(): int { let p: *int = make() consume(p) return peek(p) }",
 "alias-after-transfer":"function test(): int { let p: *int = make() let alias: *int = p consume(p) return peek(alias) }",
 "double-transfer":"function test(): int { let p: *int = make() consume(p) consume(p) return 0 }",
 "unknown-transfer":"function test(p: *int): int { consume(p) return 0 }",
 "stack-transfer":"function test(): int { let x: int = 42 consume(&x) return 0 }",
 "mixed-stack-consume":"function test(): int { let x: int = 7 let p: *int = make() return mixed(p,&x) }",
}
positive={
 "borrow-before-transfer":"function test(): int { let p: *int = make() let q: *int = choose(p,p) let v: int = peek(q) consume(p) return v }\nprint(test())",
 "owned":"function test(): int { let p: *int = make() let v: int = peek(p) consume(p) return v }\nprint(test())",
 "mixed-borrow-consume":"function test(): int { let x: int = 7 let p: *int = make() return mixed(&x,p) }\nprint(test())"
}
foreign_c="""#include <stdint.h>
#include <stdlib.h>
int64_t* make(void){int64_t* p=malloc(sizeof(*p)); if(!p) abort(); *p=42; return p;}
void consume(int64_t* p){free(p);}
int64_t peek(int64_t* p){return *p;}
int64_t mixed(int64_t* a,int64_t* p){int64_t v=*a+*p;free(p);return v;}
int64_t* choose(int64_t* a,int64_t* b){(void)b;return a;}
"""
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"test.noqeri";obj=d/"test.o";exe=d/"test";mock=d/"ffi.c";mock.write_text(foreign_c)
 for name,text in negative.items():
    src.write_text(decls+text+"\nexport function main(): int { return 0 }\n")
    for cmd in ("check","compile"):
        obj.unlink(missing_ok=True)
        result=subprocess.run([str(compiler),cmd,str(src)]+([str(obj)] if cmd=="compile" else []),capture_output=True,text=True,timeout=45)
        assert result.returncode>0 and ("-942" in result.stderr or "-943" in result.stderr) and not obj.exists(),(name,cmd,result.returncode,result.stderr)
    if name == "ambiguous-borrow-after-transfer":
        obj.unlink(missing_ok=True)
        r=subprocess.run([str(compiler),"compile","--unsafe",str(src),str(obj)],capture_output=True,text=True,timeout=45)
        assert r.returncode != 0 and "-943" in r.stderr and not obj.exists(),r
    print("PASS rejected",name)
 for name,text in positive.items():
    src.write_text(decls+text+"\n")
    subprocess.run([str(compiler),"compile",str(src),str(obj)],check=True,timeout=45)
    subprocess.run(["cc","-O2","-no-pie",str(repo/"Runtime/native/selfhost_app_rt.c"),str(mock),str(obj),"-o",str(exe)],check=True,timeout=45)
    expected="49" if name=="mixed-borrow-consume" else "42"
    assert subprocess.check_output([str(exe)],text=True,timeout=10).strip()==expected
    print("PASS executed x64",name)
    if arm64:
        subprocess.run([str(compiler),"compile-arm64",str(src),str(obj)],check=True,timeout=45)
        subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static",str(repo/"Runtime/native/selfhost_app_rt.c"),str(mock),str(obj),"-o",str(exe)],check=True,timeout=45)
        assert subprocess.check_output(["qemu-aarch64",str(exe)],text=True,timeout=20).strip()==expected
        print("PASS executed ARM64",name)
