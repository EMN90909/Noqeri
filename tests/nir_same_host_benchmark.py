#!/usr/bin/env python3
"""Compare exact compiler builds and matching GCC/LLVM on one host.

Measure end-to-end wall time for compile and process execution, not a C
in-kernel timer against another backend's process timer. All outputs must
agree before timing is reported. No performance result is silently skipped.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import random
import statistics
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
p = argparse.ArgumentParser()
p.add_argument("--main", required=True, help="Compiler built from the pinned pre-follow-up main")
p.add_argument("--candidate", required=True)
p.add_argument("--pre-hardening", help="Optional exact compiler before earlier NIR hardening")
p.add_argument("--clang", default="clang")
p.add_argument("--out", type=Path, required=True)
p.add_argument("--runs", type=int, default=7)
args = p.parse_args()
assert args.runs >= 3

def measured(command):
    start = time.perf_counter()
    r = subprocess.run(command, capture_output=True, text=True, timeout=180)
    if r.returncode: raise RuntimeError(f"{command} failed ({r.returncode}): {r.stderr}")
    return time.perf_counter()-start, r.stdout.strip()

def checksum(stdout):
    fields=stdout.split()
    if len(fields)==1:
        return int(fields[0])
    if len(fields)==4 and fields[0]=="C":
        return int(fields[2])
    raise ValueError(f"unexpected checksum format: {stdout!r}")

result = {"host": {"platform":platform.platform(), "machine":platform.machine(),
                  "cpu":next((x.split(":",1)[1].strip() for x in Path("/proc/cpuinfo").read_text().splitlines() if x.startswith("model name")),platform.processor()),
                  "cpu_count":os.cpu_count()},
          "method":"one warmup; shuffled paired executable runs; median wall time including startup; three compile repetitions; exact checksum parity",
          "compiler_versions":{"gcc":subprocess.check_output(["gcc","--version"],text=True).splitlines()[0],
                               "llvm":subprocess.check_output([args.clang,"--version"],text=True).splitlines()[0]},
          "workloads":{}}
rng=random.Random(1847)
with tempfile.TemporaryDirectory() as directory:
    tmp=Path(directory)
    for stem in ("modulo_heavy","matrix_heavy","sort_heavy","image_heavy","bandwidth"):
        src=ROOT/"benchmarks"/"suite"/f"bench_{stem}.noqeri"
        csrc=src.with_suffix(".c")
        builders={}
        for label,compiler in (("main-nir",args.main),("candidate-nir",args.candidate),
                               ("pre-hardening-nir",args.pre_hardening)):
            if compiler:
                binary=tmp/f"{stem}-{label}"
                obj=tmp/f"{stem}-{label}.o"
                builders[label]=(binary,[[compiler,"compile","--unsafe",str(src),str(obj)],
                    ["gcc","-O2","-no-pie","-z","noexecstack",str(ROOT/"Runtime"/"native"/"selfhost_app_rt.c"),str(obj),"-lpthread","-lm","-o",str(binary)]])
        gccbin=tmp/f"{stem}-gcc"
        builders["gcc-O3"]=(gccbin,[["gcc","-O3","-march=native",str(csrc),"-o",str(gccbin)]])
        ir=tmp/f"{stem}.ll"
        llvmbin=tmp/f"{stem}-llvm"
        builders["candidate-llvm-O3"]=(llvmbin,[
            [args.candidate,"compile-llvm","--unsafe",str(src),str(ir)],
            [args.clang,"-O3","-march=native","-Wno-override-module",str(ir),
             str(ROOT/"Runtime"/"native"/"selfhost_app_rt.c"),"-lpthread","-lm","-o",str(llvmbin)]])
        measurements={}
        order=list(builders);rng.shuffle(order)
        for label in order:
            binary,commands=builders[label]
            times=[]
            for i in range(4):
                elapsed=sum(measured(cmd)[0] for cmd in commands)
                if i: times.append(elapsed)
            _,stdout=measured([str(binary)])
            measurements[label]={"compile_median_s":statistics.median(times),"checksum":checksum(stdout),
                                 "binary_bytes":binary.stat().st_size,"binary_sha256":hashlib.sha256(binary.read_bytes()).hexdigest(),"samples_s":[]}
            obj=tmp/f"{stem}-{label}.o"
            if obj.exists():
                measurements[label]["native_object_sha256"]=hashlib.sha256(obj.read_bytes()).hexdigest()
        assert len({m["checksum"] for m in measurements.values()})==1,(stem,measurements)
        for _ in range(args.runs):
            rng.shuffle(order)
            for label in order:
                elapsed,stdout=measured([str(builders[label][0])])
                assert checksum(stdout)==measurements[label]["checksum"],(stem,label,stdout)
                measurements[label]["samples_s"].append(elapsed)
        for m in measurements.values():
            m["exec_median_s"]=statistics.median(m["samples_s"])
        result["workloads"][stem]=measurements
        print(stem,{k:round(v["exec_median_s"],6) for k,v in measurements.items()},flush=True)
        args.out.write_text(json.dumps(result,indent=2)+"\n")
