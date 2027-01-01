#!/usr/bin/env python3
"""Exercise real atomic publication, stale CAS, competing writers and rollback."""
import hashlib
import hmac
import os
import pathlib
import struct
import subprocess
import sys
import tempfile

root=pathlib.Path(__file__).resolve().parents[1]
compiler=pathlib.Path(sys.argv[1]).resolve()
key=bytes(32)
arm64="--arm64" in sys.argv[2:]
nested="--nested" in sys.argv[2:]
prefix=["qemu-aarch64"] if arm64 else []
cc=["aarch64-linux-gnu-gcc","-static"] if arm64 else ["cc","-no-pie"]
def envelope(version,generation,fields,payload):
    h=14695981039346656037
    values=[77,version]
    for name,tc,size,default in fields:
        values.extend([name,tc,size,size,int(default is not None)])
        if default is not None: values.append(default)
    for value in values:
        h=((h+value+0x9e3779b97f4a7c15)*1099511628211)&((1<<64)-1)
    body=b"NQLSE1\0\1"+struct.pack("<QQQQQ",77,version,h,generation,len(payload))+payload
    return body+hmac.new(key,body,hashlib.sha256).digest()
old=envelope(1,7,[(1,6,1,None),(2,9,2,None)],bytes([253,52,18]))
new=envelope(2,8,[(2,11,4,None),(1,10,4,None),(3,7,1,42)],bytes([52,18,0,0,253,255,255,255,42]))
if nested:
    from lse_nested_oracle import nested_old, nested_new
    old,new=nested_old,nested_new
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td);obj=d/"app.o";normal=d/"normal";fault=d/"fault";crash=d/"crash";uncertain=d/"uncertain"
    host=d/"host.c"
    host.write_text("""#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
int64_t host_dirfd(void){return open(getenv("NQ_LSE_TEST_DIR"),O_RDONLY|O_DIRECTORY|O_CLOEXEC);}
int64_t host_phase(void){return atoi(getenv("NQ_LSE_TEST_PHASE"));}
""")
    subprocess.run([str(compiler),"compile-arm64" if arm64 else "compile","--unsafe",str(root/"tests"/("lse_nested_persist.noqeri" if nested else "lse_posix_persist.noqeri")),str(obj)],check=True,timeout=90)
    for exe,flag in [(normal,[]),(fault,["-DNQ_LSE_TEST_FAIL_BEFORE_RENAME"]),(crash,["-DNQ_LSE_TEST_CRASH_BEFORE_RENAME"]),(uncertain,["-DNQ_LSE_TEST_UNCERTAIN_AFTER_RENAME"])]:
        subprocess.run(cc+["-O2","-z","noexecstack"]+flag+
                       [str(root/"Runtime/native/selfhost_app_rt.c"),str(root/"Runtime/native/lse_atomic_posix.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=90)
    def env(directory,phase):
        return dict(os.environ,NQ_LSE_TEST_DIR=str(directory),NQ_LSE_TEST_PHASE=str(phase))
    def run(exe,directory,phase):
        return int(subprocess.check_output(prefix+[str(exe)],env=env(directory,phase),text=True,timeout=20).strip())
    work=d/"state";work.mkdir(mode=0o700);state=work/"state.nqlse"
    assert run(normal,work,0)==0 and state.read_bytes()==old
    assert run(normal,work,0)==1 and state.read_bytes()==old
    assert run(normal,work,2)<0 and state.read_bytes()==old
    assert run(fault,work,1)<0 and state.read_bytes()==old and not list(work.glob(".state.*.tmp"))
    # A process dies after writing and fsyncing the staging file, before
    # rename. The original authenticated generation remains visible; the
    # uncommitted staging file cannot be read as committed state.
    dead=subprocess.run(prefix+[str(crash)],env=env(work,1),capture_output=True,timeout=20)
    assert dead.returncode==77 and state.read_bytes()==old
    orphan=list(work.glob(".state.*.tmp"))
    assert len(orphan)==1 and orphan[0].read_bytes()==new
    # Independent processes start with the exact same authenticated expected
    # generation; only one wins the locked compare-and-swap.
    children=[subprocess.Popen(prefix+[str(normal)],env=env(work,1),text=True,stdout=subprocess.PIPE) for _ in range(2)]
    results=[int(p.communicate(timeout=20)[0]) for p in children]
    assert sorted(results)==[0,1] and all(p.returncode==0 for p in children),results
    assert state.read_bytes()==new and list(work.glob(".state.*.tmp"))==orphan
    assert run(normal,work,1)==1 and state.read_bytes()==new
    # A directory-sync failure after rename is not a rollback. Report
    # uncertain and require re-read; never automatically retry an old generation.
    ambiguous=d/"ambiguous";ambiguous.mkdir(mode=0o700)
    assert run(normal,ambiguous,0)==0
    assert run(uncertain,ambiguous,1)==2
    assert (ambiguous/"state.nqlse").read_bytes()==new
    assert run(normal,ambiguous,1)==1
    # Symlink is not a valid state file; no data outside the directory changes.
    outside=d/"outside";outside.write_bytes(old)
    malicious=d/"symlink";malicious.mkdir(mode=0o700)
    (malicious/"state.nqlse").symlink_to(outside)
    assert run(normal,malicious,1)<0 and outside.read_bytes()==old
    print("PASS persistent nested v1→v2" if nested else "PASS persistent scalar v1→v2", "exact authenticated bytes, restart/stale CAS, two-writer race, pre-rename rollback/crash and symlink refusal")
