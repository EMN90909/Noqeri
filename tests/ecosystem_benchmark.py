#!/usr/bin/env python3
"""Matched-input library benchmark; correctness precedes performance.
Reports process-inclusive wall time and peak RSS, not isolated kernel latency.
"""
import json
import pathlib
import re
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
NQ = pathlib.Path(sys.argv[1]).resolve()
WORK = pathlib.Path(sys.argv[2]).resolve()
OUT = pathlib.Path(sys.argv[3]).resolve()
WORK.mkdir(parents=True, exist_ok=True)
OUT.parent.mkdir(parents=True, exist_ok=True)
N = 4096
ROUNDS = 256
TRIALS = 7

def call(args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, text=True, timeout=180, **kwargs)

def measure(command, expected, tmp):
    # Verify every trial, including warmups, before accepting timings.
    for _ in range(2):
        got = call(command, capture_output=True).stdout.strip()
        if got != str(expected):
            raise RuntimeError(f"incorrect output: {got!r} != {expected!r}")
    times, rss = [], []
    for _ in range(TRIALS):
        stamp = time.perf_counter()
        got = call(["/usr/bin/time", "-f", "%M", "-o", tmp / "rss.txt", *command], capture_output=True).stdout.strip()
        times.append((time.perf_counter() - stamp) * 1000)
        if got != str(expected):
            raise RuntimeError(f"incorrect output: {got!r} != {expected!r}")
        rss.append(int((tmp / "rss.txt").read_text().strip()))
    return {"median_ms": statistics.median(times), "min_ms": min(times),
            "max_ms": max(times), "max_rss_kib": max(rss), "trials": TRIALS}

def get_repo(name):
    repo = WORK / name
    if not repo.exists():
        call(["git", "clone", "--depth", "1", f"https://github.com/EMN90909/{name}.git", repo])
    return repo

nqsrc = """import "../src/bytes.noqeri"
let data: [u8; 4096]
let i: usize = 0 as usize
while i < 4096 as usize {
    data[i] = (i % 251 as usize) as u8
    i = i + 1 as usize
}
let acc: i64 = 0 as i64
let r: usize = 0 as usize
while r < 256 as usize {
    data[0 as usize] = (r % 251 as usize) as u8
    acc = acc + octetChecksum8(slice(&data[0 as usize], 4096 as usize)) as i64
    r = r + 1 as usize
}
print(acc)
"""
csrc = """#include <stdint.h>
#include <stdio.h>
int main(void) {
    unsigned char a[4096];
    for (unsigned i=0;i<4096;i++) a[i]=i%251;
    unsigned total=0;
    for (unsigned r=0;r<256;r++) {
        a[0]=r%251;
        unsigned sum=0;
        for (unsigned i=0;i<4096;i++) sum+=a[i];
        total+=sum%256;
    }
    printf("%u\\n",total);
}
"""
rustsrc = """fn main() {
    let mut a = [0u8; 4096];
    for (i,b) in a.iter_mut().enumerate() { *b=(i%251) as u8; }
    let mut total=0u32;
    for r in 0..256 { a[0]=(r%251) as u8; total+=a.iter().map(|&b| b as u32).sum::<u32>()%256; }
    println!("{}",total);
}
"""
gosrc = """package main
import "fmt"
func main() {
    var a [4096]byte
    for i := range a { a[i]=byte(i%251) }
    total:=0
    for r:=0;r<256;r++ { a[0]=byte(r%251); s:=0; for _,b:=range a {s+=int(b)}; total+=s%256 }
    fmt.Println(total)
}
"""
pysrc = """a=bytearray(i%251 for i in range(4096))
total=0
for r in range(256):
    a[0]=r%251
    total+=sum(a)%256
print(total)
"""
data = bytearray(i % 251 for i in range(N))
expected = 0
for r in range(ROUNDS):
    data[0] = r % 251
    expected += sum(data) % 256
repo = get_repo("noqeri-bytes")
head = call(["git", "-C", repo, "rev-parse", "HEAD"], capture_output=True).stdout.strip()
src = repo / "tests" / "ecosystem_benchmark.noqeri"
if src.exists():
    raise RuntimeError("refusing to overwrite an existing source file")
src.write_text(nqsrc)
report = {"workload": "8-bit checksum, 4096 bytes x 256 rounds", "expected": expected,
          "library_commit": head, "measurement": "process-inclusive wall time, Linux peak RSS", "results": {}}
failures = 0
try:
    with tempfile.TemporaryDirectory() as d:
        tmp = pathlib.Path(d)
        for name, body in [("bench.c",csrc),("bench.rs",rustsrc),("bench.go",gosrc),("bench.py",pysrc)]:
            (tmp / name).write_text(body)
        variants = [
            ("Noqeri native C compatibility", [NQ,"build-exe",src,tmp/"nq-c","--backend=c","-O3"], [tmp/"nq-c"]),
            ("Noqeri LLVM AOT", [NQ,"build-exe",src,tmp/"nq-llvm","--backend=llvm","-O3"], [tmp/"nq-llvm"]),
            ("C GCC O3", ["cc","-O3",tmp/"bench.c","-o",tmp/"c"], [tmp/"c"]),
            ("Rust O3", ["rustc","-C","opt-level=3",tmp/"bench.rs","-o",tmp/"rust"], [tmp/"rust"]),
            ("Go default optimization", ["go","build","-o",tmp/"go",tmp/"bench.go"], [tmp/"go"]),
            ("Python built-in sum", [], [sys.executable,tmp/"bench.py"]),
        ]
        for name, build, run in variants:
            try:
                start = time.perf_counter()
                if build:
                    completed = call(build, capture_output=True)
                    if not pathlib.Path(run[0]).is_file():
                        raise RuntimeError(f"compiler produced no executable: {completed.stdout} {completed.stderr}")
                elapsed = (time.perf_counter()-start)*1000 if build else None
                result = measure(run, expected, tmp)
                result["build_ms"] = elapsed
                result["binary_bytes"] = pathlib.Path(run[0]).stat().st_size if build else None
                report["results"][name] = result
            except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
                failures += 1
                report["results"][name] = {"error": str(exc), "stderr": str(getattr(exc,"stderr",""))[-3000:]}
finally:
    src.unlink(missing_ok=True)
    OUT.write_text(json.dumps(report, indent=2)+"\n")
    print(OUT.read_text())
sys.exit(1 if failures else 0)
