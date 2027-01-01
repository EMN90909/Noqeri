#!/usr/bin/env python3
"""Check authenticated version/generation headers and actual migrated bytes independently."""
import hashlib
import hmac
import pathlib
import struct
import subprocess
import sys
import tempfile

root=pathlib.Path(__file__).resolve().parents[1]
compiler=pathlib.Path(sys.argv[1]).resolve()
key=bytes(32)
def fingerprint(version,fields):
    h=14695981039346656037
    values=[77,version]
    for name,tc,size,default in fields:
        values.extend([name,tc,size,size,int(default is not None)])
        if default is not None:
            values.append(default)
    for value in values:
        h=((h+value+0x9e3779b97f4a7c15)*1099511628211)&((1<<64)-1)
    return h
def envelope(version,generation,fields,payload):
    header=b"NQLSE1\0\1"+struct.pack("<QQQQQ",77,version,fingerprint(version,fields),generation,len(payload))
    body=header+payload
    return body+hmac.new(key,body,hashlib.sha256).digest()
old=envelope(1,7,[(1,6,1,None),(2,9,2,None)],bytes([253,52,18]))
new=envelope(2,8,[(2,11,4,None),(1,10,4,None),(3,7,1,42)],bytes([52,18,0,0,253,255,255,255,42]))
with tempfile.TemporaryDirectory() as td:
    exe=pathlib.Path(td)/"snapshot"
    subprocess.run([str(compiler),"build-exe","--unsafe",str(root/"tests/lse_snapshot_migration.noqeri"),str(exe)],check=True,timeout=90)
    actual=[int(line) for line in subprocess.check_output([str(exe)],text=True,timeout=60).splitlines()]
    assert actual==list(old+new)+[0],actual
    print("PASS authenticated state headers and migration, wrong key, tamper, stale generation, truncation, independent bytes/HMAC")
