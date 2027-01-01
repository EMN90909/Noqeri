#!/usr/bin/env python3
"""Independent ChaCha20-Poly1305 oracle, executed native and AArch64."""
import argparse
import pathlib
import random
import subprocess
import tempfile
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305

p = argparse.ArgumentParser()
p.add_argument("compiler")
p.add_argument("--arm64", action="store_true")
a = p.parse_args()
compiler = pathlib.Path(a.compiler).resolve()
root = pathlib.Path(__file__).resolve().parents[1]
rng = random.Random(7337)
with tempfile.TemporaryDirectory() as td:
    d = pathlib.Path(td)
    host = d / "host.c"
    host.write_text(r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
static uint8_t data[4][256]; static size_t lens[4];
static void load(void) {
    static int loaded;
    if (loaded) return;
    for (int i=0;i<4;i++) {
        int hi,lo;
        while ((hi=getchar())!='\n') {
            lo=getchar();
            if (hi==EOF||lo==EOF||lens[i]>=256) exit(99);
            char b[3]={(char)hi,(char)lo,0};
            data[i][lens[i]++]=(uint8_t)strtol(b,NULL,16);
        }
    }
    loaded=1;
}
int64_t oracle_byte(int64_t kind,size_t i){load(); if(kind<0||kind>3||i>=lens[kind])exit(98);return data[kind][i];}
int64_t oracle_len(int64_t kind){load();return (int64_t)lens[kind];}
void oracle_emit(int64_t kind,size_t i,uint8_t v){(void)kind;(void)i;printf("%02x",(unsigned)v);}
''')
    targets = ["x64"] + (["arm64"] if a.arm64 else [])
    for target in targets:
        obj=d/"a.o"; exe=d/"a"
        subprocess.run([str(compiler),"compile-arm64" if target=="arm64" else "compile","--unsafe",str(root/"tests/rev_aead_oracle.noqeri"),str(obj)],check=True,timeout=120)
        cc="aarch64-linux-gnu-gcc" if target=="arm64" else "cc"
        subprocess.run([cc,"-O2","-static" if target=="arm64" else "-no-pie","-Wl,-z,noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(host),str(obj),"-o",str(exe)],check=True,timeout=120)
        for al,pl in [(0,0),(0,1),(1,0),(1,1),(15,15),(16,16),(17,17),(12,114),(31,63),(32,64),(33,65),(64,128),(127,255),(256,256)]:
            key=rng.randbytes(32); nonce=rng.randbytes(12); aad=rng.randbytes(al); pt=rng.randbytes(pl)
            expect=ChaCha20Poly1305(key).encrypt(nonce,pt,aad)
            run=(["qemu-aarch64"] if target=="arm64" else [])+[str(exe)]
            r=subprocess.run(run,input="\n".join(x.hex() for x in (key,nonce,aad,pt))+"\n",text=True,capture_output=True,timeout=30)
            assert r.returncode==0 and r.stdout==expect.hex()+"0\n",(target,al,pl,r.returncode,r.stdout,expect.hex(),r.stderr)
        print("PASS",target,"14 independent AEAD vectors, full ciphertext/tag, tamper leaves output untouched")
