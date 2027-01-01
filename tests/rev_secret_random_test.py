#!/usr/bin/env python3
"""Secret random journal: independent bytes and fault injection on native targets."""
import argparse, hashlib, hmac, pathlib, struct, subprocess, tempfile
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
p=argparse.ArgumentParser()
p.add_argument("compiler")
p.add_argument("--arm64",action="store_true")
a=p.parse_args()
c=pathlib.Path(a.compiler).resolve()
root=pathlib.Path(__file__).resolve().parents[1]
master=bytes(range(1,33)); program=bytes(range(33,65)); session=bytes(range(65,97))
auth=hmac.digest(master,b"NQREVR1\x01"+program+session,"sha256")
key=hmac.digest(master,b"NQREVR1\x02"+program+session,"sha256")
trace=b"NQREV3\0\1"+struct.pack("<I",2)
chain=bytes(32)
for idx,id_bytes in enumerate((b"abc",b"def")):
    random=bytes(range(44*idx,44*(idx+1)))
    aad=b"NQREVR1\0"+program+session+hashlib.sha256(id_bytes).digest()+struct.pack("<Q",idx)
    payload=random[:12]+ChaCha20Poly1305(key).encrypt(random[:12],random[12:],aad)
    digest=hashlib.sha256(payload).digest()
    header=b"\x01"+struct.pack("<II",len(id_bytes),len(payload))
    chain=hashlib.sha256(chain+header+digest+hashlib.sha256(id_bytes).digest()+digest).digest()
    trace+=header+id_bytes+payload+digest+chain
proof=hmac.digest(auth,chain+struct.pack("<Q",2),"sha256")
assert len(trace)==284
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td); host=d/"host.c"; obj=d/"test.o"; exe=d/"test"
    host.write_text(r'''
#include <stdint.h>
#include <stdio.h>
static int64_t calls,mode;
int64_t mock_count(void){return calls;}
void mock_mode(int64_t m){mode=m;}
void mock_emit(uint8_t v){printf("%02x",(unsigned)v);}
int64_t nq_rev_random44(uint8_t *out){
    int64_t k=calls++;
    if(mode==1)return -1;
    for(int i=0;i<44;i++)out[i]=(uint8_t)((mode==2?0:k*44)+i);
    return 0;
}
''')
    for target in ["x64"]+(["arm64"] if a.arm64 else []):
        arm=target=="arm64"
        subprocess.run([str(c),"compile-arm64" if arm else "compile","--unsafe",str(root/"tests/rev_secret_random_test.noqeri"),str(obj)],check=True,timeout=120)
        subprocess.run(["aarch64-linux-gnu-gcc" if arm else "cc","-O2","-static" if arm else "-no-pie","-Wl,-z,noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=120)
        r=subprocess.run((["qemu-aarch64"] if arm else [])+[str(exe)],capture_output=True,text=True,timeout=30)
        assert r.returncode==0 and r.stdout==(trace+proof).hex()+"0\n",(target,r, (trace+proof).hex())
        print("PASS",target,"secret random ciphertext/tag/proof independent bytes, order, key, tamper, exhaustion, nonce collision and host failure")
        subprocess.run([str(c),"compile-arm64" if arm else "compile","--unsafe",str(root/"tests/rev_secret_random_real.noqeri"),str(obj)],check=True,timeout=120)
        subprocess.run(["aarch64-linux-gnu-gcc" if arm else "cc","-O2","-static" if arm else "-no-pie","-Wl,-z,noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(root/"Runtime/native/rev_random_linux.c"),str(obj),"-o",str(exe)],check=True,timeout=120)
        r=subprocess.run((["qemu-aarch64"] if arm else [])+[str(exe)],capture_output=True,text=True,timeout=30)
        assert r.returncode==0 and r.stdout=="0\n",(target,r)
        print("PASS",target,"actual Linux getrandom record and replay")
