#!/usr/bin/env python3
"""The archived NQRI host must not elevate arbitrary manifests."""
import pathlib, subprocess, tempfile, sys
vm=pathlib.Path(sys.argv[1]).resolve()
seed=pathlib.Path(sys.argv[2]).resolve()
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"unsafe.noqeri";manifest=d/"manifest.txt";out=d/"out.nqri"
 src.write_text("function read(p: *int): int { return p[0] }\nexport function main(): int { return 0 }\n")
 manifest.write_text(src.name+"\n")
 for verb in ("compile","compile-manifest"):
    args=[str(seed),str(src),str(out),"3"] if verb=="compile" else [str(seed),str(d),str(manifest),str(out),"3"]
    out.unlink(missing_ok=True)
    denied=subprocess.run([str(vm),verb,*args],capture_output=True,text=True,timeout=120)
    assert denied.returncode>0 and not out.exists() and "-209" in denied.stderr,(verb,denied.returncode,denied.stderr)
    allowed=subprocess.run([str(vm),verb,"--unsafe",*args],capture_output=True,text=True,timeout=120)
    assert allowed.returncode==0 and out.is_file() and out.stat().st_size>0,(verb,allowed.returncode,allowed.stderr)
    print("PASS NQRI",verb,"default denied / explicit unsafe accepted")
