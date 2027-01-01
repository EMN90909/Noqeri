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
arm64="--arm64" in sys.argv[2:]
def execute(source,exe):
    if arm64:
        obj=exe.with_suffix(".o")
        subprocess.run([str(compiler),"compile-arm64","--unsafe",str(source),str(obj)],check=True,timeout=90)
        subprocess.run(["aarch64-linux-gnu-gcc","-O2","-static","-z","noexecstack",str(root/"Runtime/native/selfhost_app_rt.c"),str(obj),"-o",str(exe)],check=True,timeout=90)
    else:
        subprocess.run([str(compiler),"build-exe","--unsafe",str(source),str(exe)],check=True,timeout=90)
    return [int(line) for line in subprocess.check_output((["qemu-aarch64"] if arm64 else [])+[str(exe)],text=True,timeout=60).splitlines()]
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
    actual=execute(root/"tests/lse_snapshot_migration.noqeri",exe)
    assert actual==list(old+new)+[0],actual
    print("PASS authenticated state headers and migration, wrong key, tamper, stale generation, truncation, independent bytes/HMAC")


# Check the exact array descriptor and byte format without depending on the
# implementation's encoder. Existing scalar format above must not change.
def array_envelope(version,generation,fields,payload):
    h=14695981039346656037
    values=[888,version]
    for name,tc,size,width,count,default in fields:
        values.extend([name,tc,size,width,int(default is not None)])
        if default is not None:
            values.append(default)
        values.extend([(1<<64)-1,count])
    for value in values:
        h=((h+value+0x9e3779b97f4a7c15)*1099511628211)&((1<<64)-1)
    header=b"NQLSE1\0\1"+struct.pack("<QQQQQ",888,version,h,generation,len(payload))
    body=header+payload
    return body+hmac.new(key,body,hashlib.sha256).digest()
array_old=array_envelope(1,9,[(1,6,2,1,2,None),(2,7,2,1,2,None),(3,2,2,1,2,None)],bytes([128,127,255,42,0,1]))
array_new=array_envelope(2,10,[(2,9,4,2,2,None),(1,10,8,4,2,None),(3,2,2,1,2,None),(4,8,6,2,3,(1<<64)-2)],bytes([255,0,42,0,128,255,255,255,127,0,0,0,0,1,254,255,254,255,254,255]))
with tempfile.TemporaryDirectory() as td:
    exe=pathlib.Path(td)/"array-snapshot"
    actual=execute(root/"tests/lse_array_migration.noqeri",exe)
    assert actual==list(array_old+array_new)+[0],actual
    print("PASS independent array snapshot bytes/HMAC, widening, broadcast default, noninitial bool rejection, shape fingerprint")

from lse_nested_oracle import nested_old, nested_new
with tempfile.TemporaryDirectory() as td:
    actual=execute(root/"tests/lse_nested_migration.noqeri",pathlib.Path(td)/"nested-snapshot")
    assert actual==list(nested_old+nested_new)+[0],actual
    print("PASS recursive named-record paths, forward reference, cycle rejection, widening, independent nested snapshot/HMAC")
