#!/usr/bin/env python3
"""Execute explicit public clock record/replay, with independent canonical proof."""
import hashlib
import hmac
import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
compiler = pathlib.Path(sys.argv[1]).resolve()
arm64 = "--arm64" in sys.argv[2:]
key = bytes(32)
chain = bytes(32)
trace = b"NQREV3\x00\x01" + struct.pack("<I", 3)
for ident, result in [(b"v1:a", 123), (b"v1:b", 124), (b"v1:a", (1<<64)-1)]:
    payload = struct.pack("<QQQ", 1, 0, result)
    result_hash = hashlib.sha256(struct.pack("<Q", result)).digest()
    header = b"\x00" + struct.pack("<II", len(ident), len(payload))
    chain = hashlib.sha256(chain + header + result_hash +
                           hashlib.sha256(ident).digest() + hashlib.sha256(payload).digest()).digest()
    trace += header + ident + payload + result_hash + chain
proof = hmac.new(key, chain + struct.pack("<Q", 3), hashlib.sha256).digest()
with tempfile.TemporaryDirectory() as td:
    d = pathlib.Path(td)
    mock = d/"clock.c"
    mock.write_text("""#include <stdint.h>
static int64_t count;
int64_t nq_rev_monotonic_millis(void) {return (++count == 3) ? -1 : 122 + count;}
int64_t host_call_count(void) {return count;}
""")
    for target in (["x64","arm64"] if arm64 else ["x64"]):
        for filename, host, expected in [
            ("rev_scalar_clock.noqeri",mock,list(trace+proof)+[0]),
            ("rev_scalar_real_clock.noqeri",root/"Runtime/native/rev_clock.c",[0]),
        ]:
            obj, exe = d/"app.o",d/"app"
            command = "compile-arm64" if target=="arm64" else "compile"
            cc = ["aarch64-linux-gnu-gcc","-static"] if target=="arm64" else ["cc","-no-pie"]
            runner = ["qemu-aarch64"] if target=="arm64" else []
            subprocess.run([str(compiler),command,"--unsafe",str(root/"tests"/filename),str(obj)],check=True,timeout=90)
            subprocess.run(cc+["-O2","-z","noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=60)
            result = subprocess.check_output(runner+[str(exe)],text=True,timeout=60)
            values = [int(line) for line in result.splitlines()]
            assert values==expected,(target,filename,values,expected)
            print(f"PASS {target} {filename}")
