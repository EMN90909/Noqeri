#!/usr/bin/env python3
"""Exact function-scoped static capabilities, transitive recursion, foreign policy."""
import pathlib
import subprocess
import sys
import tempfile
c=pathlib.Path(sys.argv[1]).resolve()
root=pathlib.Path(__file__).resolve().parents[1]
arm="--arm64" in sys.argv[2:]
net="effect Http { http_get() -> int }\n"
clk="effect Clock { clock_now() -> int }\n"
helper="function fetch() -> int uses Http { return Http.http_get() }\n"
neg={
 "direct": net+"// @fnroc(caps=none)\nfunction test() -> int uses Http { return Http.http_get() }",
 "transitive": net+helper+"// @fnroc(caps=clock)\nfunction test() -> int uses Http { return fetch() }",
 "recursive": net+"""function a(n:int) -> int uses Http { if n<=0 { return Http.http_get() } return b(n-1) }
 // @fnroc(caps=none)
 function b(n:int) -> int uses Http { return a(n) }""",
 "stdout": "// @fnroc(caps=none)\nfunction test(): int { print(42) return 0 }",
 "foreign-transitive": "// @tib(caps=file)\n@abi(\"C\") extern function host(): i64\nfunction helper(): int { return host() as int }\n// @fnroc(caps=none)\nfunction test(): int { return helper() }",
 "foreign-denied": "// @tib(caps=file)\n@abi(\"C\") extern function host(): i64\n// @fnroc(caps=none)\nfunction test(): int { return host() as int }",
 "foreign-undeclared": "@abi(\"C\") extern function host(): i64\n// @fnroc(caps=none)\nfunction test(): int { return host() as int }",
 "malformed": "// @fnroc(notcaps=none)\nfunction test(): int { return 0 }",
 "duplicate": "// @fnroc(caps=none)\n// @fnroc(caps=none)\nfunction test(): int { return 0 }",
 "detached": "// @fnroc(caps=none)\nrecord Value { x:int }\nfunction test(): int { return 0 }",
 "unsupported-resource": "// @fnroc(caps=none; cpu_seconds=1)\nfunction test(): int { return 0 }",
 "unknown": "effect Mystery { clockwork() -> int }\n// @fnroc(caps=clock)\nfunction test() -> int uses Mystery { return Mystery.clockwork() }",
 "global-narrower": "// @roc(caps=none)\n"+net+"// @fnroc(caps=network)\nfunction test() -> int uses Http { return Http.http_get() }",
}
positive={
 "isolated": net+helper+"// @fnroc(caps=none)\nfunction test(): int { return 42 }",
 "transitive": net+helper+"// @fnroc(caps=network)\nexport function test() -> int uses Http { return fetch() }",
 "recursion": net+"""function a(n:int) -> int uses Http { if n<=0 { return Http.http_get() } return b(n-1) }
 // @fnroc(caps=network)
 function b(n:int) -> int uses Http { return a(n) }""",
 "foreign": "// @tib(caps=file)\n@abi(\"C\") extern function host(): i64\n// @fnroc(caps=file)\nfunction test(): int { return host() as int }",
 "multiple": clk+net+"// @fnroc(caps=clock)\nfunction time() -> int uses Clock { return Clock.clock_now() }\n// @fnroc(caps=network)\nfunction fetch() -> int uses Http { return Http.http_get() }",
 "comment-inert": "/* // @fnroc(caps=none) */\nfunction test(): int { return 42 }",
}
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"case.noqeri";obj=d/"case.o";exe=d/"case"
 for name,source in neg.items():
    src.write_text(source+"\nfunction main(): int { return 0 }\n")
    for mode in (("check","compile","compile-arm64","compile-llvm","emit-c") if arm else ("check","compile")):
        obj.unlink(missing_ok=True)
        r=subprocess.run([str(c),mode,str(src)]+([str(obj)] if mode!="check" else []),capture_output=True,text=True,timeout=60)
        assert r.returncode!=0 and ("-975" in r.stderr or "-977" in r.stderr or "NQR-ROC1002" in r.stderr or "NQR-TIB1004" in r.stderr) and not obj.exists(),(name,mode,r)
    print("PASS scoped rejection",name)
 for name,source in positive.items():
    src.write_text(source+"\nfunction main(): int { return 0 }\n")
    r=subprocess.run([str(c),"check",str(src)],capture_output=True,text=True,timeout=60)
    assert r.returncode==0,(name,r)
    print("PASS scoped positive",name)
 src.write_text("// @fnroc(caps=stdout)\nfunction main(): int { print(42) return 0 }\n")
 subprocess.run([str(c),"build-exe",str(src),"-o",str(exe)],check=True,timeout=60)
 assert subprocess.check_output([str(exe)],text=True,timeout=5).strip()=="42"
 print("PASS scoped native executable")
 # Transitive scoped call resolves to a real C effect provider and executes
 # without changing the two ordered clock calls.
 src.write_text(clk+"""// @fnroc(caps=clock)
function helper() -> int uses Clock { return Clock.clock_now() + Clock.clock_now() }
// @fnroc(caps=clock,stdout)
function run() -> int uses Clock { print(helper()) return 0 }
print(run())
""")
 host=d/"clock.c"
 host.write_text("#include <stdint.h>\nstatic int64_t n;\nint64_t Clock_clock_now(void){n+=10;return n;}\n")
 subprocess.run([str(c),"compile-arm64" if arm else "compile",str(src),str(obj)],check=True,timeout=60)
 cc=["aarch64-linux-gnu-gcc","-static"] if arm else ["cc","-no-pie"]
 subprocess.run(cc+["-O2","-z","noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
 assert subprocess.check_output((["qemu-aarch64"] if arm else [])+[str(exe)],text=True,timeout=10).strip()=="30\n0"
 print("PASS scoped real clock effect execution", "ARM64" if arm else "x64")
 # Even lexical unsafe does not grant arbitrary effects under a contract.
 for marker in ("@roc","@fnroc"):
    src.write_text("// "+marker+"(caps=none)\nfunction main(): int { unsafe { asm(\"nop\") } return 0 }\n")
    r=subprocess.run([str(c),"check",str(src)],capture_output=True,text=True,timeout=60)
    assert r.returncode!=0 and ("-975" in r.stderr or "NQR-ROC1002" in r.stderr),(marker,r)
 print("PASS raw assembly effects denied under both contract scopes")
