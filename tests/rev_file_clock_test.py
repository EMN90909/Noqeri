#!/usr/bin/env python3
"""Cross-process authenticated public REV, independent bytes and failure injection."""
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
arm="--arm64" in sys.argv[2:]
strict="--session" in sys.argv[2:]
cc=["aarch64-linux-gnu-gcc","-static"] if arm else ["cc","-no-pie"]
runner=["qemu-aarch64"] if arm else []
trace=b"NQREV3\x00\x01"+struct.pack("<I",3)
chain=bytes(32)
for ident,result in [(b"v1:a",123),(b"v1:b",124),(b"v1:a",(1<<64)-1)]:
    body=struct.pack("<QQQ",1,0,result)
    digest=hashlib.sha256(struct.pack("<Q",result)).digest()
    header=b"\x00"+struct.pack("<II",len(ident),len(body))
    chain=hashlib.sha256(chain+header+digest+hashlib.sha256(ident).digest()+hashlib.sha256(body).digest()).digest()
    trace+=header+ident+body+digest+chain
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td); obj=d/"app.o";host=d/"host.c"
    host.write_text("""#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
static int64_t count;
int64_t nq_rev_monotonic_millis(void){return (++count==3)?-1:122+count;}
int64_t host_call_count(void){return count;}
int64_t host_dirfd(void){return open(getenv("NQ_REV_DIR"),O_RDONLY|O_DIRECTORY|O_CLOEXEC);}
int64_t host_phase(void){return atoi(getenv("NQ_REV_PHASE"));}
int64_t host_program_byte(size_t i){const char*s=getenv("NQ_REV_PROGRAM");if(!s||strlen(s)!=64||i>=32)abort();char b[3]={s[2*i],s[2*i+1],0};return strtol(b,0,16);}
""")
    subprocess.run([str(compiler),"compile-arm64" if arm else "compile","--unsafe",str(root/"tests"/("rev_session_clock.noqeri" if strict else "rev_file_clock.noqeri")),str(obj)],check=True,timeout=90)
    paths={}
    for mode,flag in [("normal",[]),("fault",["-DNQ_REV_TEST_FAIL_BEFORE_RENAME"]),("crash",["-DNQ_REV_TEST_CRASH_BEFORE_RENAME"]),("uncertain",["-DNQ_REV_TEST_UNCERTAIN_AFTER_RENAME"])]:
        exe=d/mode;paths[mode]=exe
        subprocess.run(cc+["-O2","-Wall","-Wextra","-Werror","-z","noexecstack"]+flag+[str(root/"Runtime/native/selfhost_app_rt.c"),str(root/"Runtime/native/rev_file_linux.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=90)
    # Bind the test to the normal executable's measured SHA-256. Fault-injected
    # test-only builds use the normal artifact identity to isolate I/O faults.
    program=hashlib.sha256(paths["normal"].read_bytes()).digest()
    session=bytes(range(1,33))
    key=hmac.new(bytes(32),b"NQREVF1\0"+program+session,hashlib.sha256).digest()
    proof=hmac.new(key,chain+struct.pack("<Q",3),hashlib.sha256).digest()
    expected=b"NQREVF1\0"+program+session+struct.pack("<Q",len(trace))+trace+proof
    def env(directory,phase):
        return dict(os.environ,NQ_REV_DIR=str(directory),NQ_REV_PHASE=str(phase),NQ_REV_PROGRAM=program.hex())
    def new(name):
        p=d/name;p.mkdir(mode=0o700);return p
    def run(mode,directory,phase):
        return int(subprocess.check_output(runner+[str(paths[mode])],env=env(directory,phase),text=True,timeout=30).strip())
    w=new("normal-dir"); f=w/"trace.nqrev"
    assert run("normal",w,5)==-10 and not f.exists()
    assert run("normal",w,0)==0 and f.read_bytes()==expected
    assert run("normal",w,1)==0
    assert run("normal",w,0)==1 and f.read_bytes()==expected
    for phase in (2,3,4): assert run("normal",w,phase)==-10
    if strict:
        for phase in (6,7,8,9,10): assert run("normal",w,phase)==-10,phase
    for offset in (0,8,40,72,100,len(expected)-1):
        bad=bytearray(expected);bad[offset]^=1;f.write_bytes(bad)
        assert run("normal",w,1)==-10,(offset,run("normal",w,1))
    for malformed in (expected[:-1],expected+b"x"):
        f.write_bytes(malformed); assert run("normal",w,1)==-10
    f.write_bytes(expected); f.chmod(0o644)
    assert run("normal",w,1)==-10;f.chmod(0o600)
    hard=w/"hard";os.link(f,hard)
    assert run("normal",w,1)==-10;hard.unlink()
    assert run("normal",w,1)==0
    w.chmod(0o755);assert run("normal",w,1)==-10;w.chmod(0o700)
    other=new("other"); outside=other/"outside";outside.write_bytes(expected);outside.chmod(0o600)
    symlink=new("symlink");(symlink/"trace.nqrev").symlink_to(outside)
    assert run("normal",symlink,1)==-10
    assert run("normal",symlink,0)==1 and outside.read_bytes()==expected
    fault=new("fault-dir")
    assert run("fault",fault,0)<0 and not list(fault.iterdir())
    crash=new("crash-dir")
    dead=subprocess.run(runner+[str(paths["crash"])],env=env(crash,0),capture_output=True,timeout=30)
    assert dead.returncode==77 and not (crash/"trace.nqrev").exists()
    assert run("normal",crash,1)==-10
    assert run("normal",crash,0)==0 and run("normal",crash,1)==0
    uncertain=new("uncertain-dir")
    assert run("uncertain",uncertain,0)==2 and run("normal",uncertain,1)==0
    race=new("race")
    children=[subprocess.Popen(runner+[str(paths["normal"])],env=env(race,0),stdout=subprocess.PIPE,text=True) for _ in range(2)]
    results=[int(p.communicate(timeout=30)[0]) for p in children]
    assert sorted(results)==[0,1] and all(p.returncode==0 for p in children)
    assert (race/"trace.nqrev").read_bytes()==expected and run("normal",race,1)==0
    print("PASS strict session REV" if strict else "PASS durable REV", "ARM64" if arm else "x64", "exact bytes, cross-process replay, identity/key/tamper rejection, crash, race, uncertainty, link and permission checks")
