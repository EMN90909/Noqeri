#!/usr/bin/env python3
"""Execute direct NIR-generated scalar object on matching host with C ABI."""
import argparse
from pathlib import Path
import platform
import subprocess
import tempfile

p=argparse.ArgumentParser()
p.add_argument("--target",required=True)
p.add_argument("--object",type=Path,required=True)
p.add_argument("--cc",default="clang")
a=p.parse_args()
hosts={"linux-64":("Linux","x86_64"),"linux-arm64":("Linux","aarch64"),
       "windows-64":("Windows","amd64"),"macos-64":("Darwin","x86_64"),
       "macos-arm64":("Darwin","arm64"),"freebsd-64":("FreeBSD","amd64")}
host,arch=hosts[a.target]
assert platform.system()==host
actual=platform.machine().lower()
assert actual==arch or {actual,arch}=={"x86_64","amd64"} or {actual,arch}=={"arm64","aarch64"}
with tempfile.TemporaryDirectory() as t:
    exe=Path(t)/("native-leaf.exe" if host=="Windows" else "native-leaf")
    subprocess.run([a.cc,str(Path(__file__).with_name("nir_native_leaf_host.c")),str(a.object.resolve()),"-o",str(exe)],check=True)
    r=subprocess.run([str(exe)],text=True,capture_output=True,timeout=15,check=True)
    assert r.stdout.splitlines()==["46","113"],r.stdout
    print(f"EXECUTED DIRECT NIR NATIVE LEAF {a.target}: {r.stdout.splitlines()}")
