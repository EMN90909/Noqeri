#!/usr/bin/env python3
"""Benchmark Self-Hosted Stage-4 NIR Compiler vs C++ Host Compiler (LLVM & C backends)."""
import argparse
import json
import os
import re
import statistics
import subprocess
import tempfile

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../.."))
NOQERI_CPP = os.environ.get("NOQERI_BIN", os.path.join(ROOT_DIR, "build/noqeri"))
NOQERI_SH = os.environ.get(
    "NOQERI_SELFHOST_BIN",
    os.path.join(ROOT_DIR, "build-selfhost-native/noqeri-stage4-native"),
)
HARNESS_RSS_SRC = os.path.join(SCRIPT_DIR, "harness_rss.c")
HARNESS_RSS_BIN = os.path.join(SCRIPT_DIR, "harness_rss")
MEASURE_RE = re.compile(r"__NQ_MEASURE__\s+wall_s=([0-9.]+)\s+maxrss_kb=(\d+)")


def ensure_harness_rss():
    if not os.path.exists(HARNESS_RSS_BIN) or os.path.getmtime(HARNESS_RSS_SRC) > os.path.getmtime(HARNESS_RSS_BIN):
        subprocess.run(["gcc", "-O2", HARNESS_RSS_SRC, "-o", HARNESS_RSS_BIN], check=True)


def run_measured(cmd):
    res = subprocess.run([HARNESS_RSS_BIN, *cmd], capture_output=True, text=True, check=True)
    m = MEASURE_RE.search(res.stderr)
    if not m:
        raise RuntimeError(f"Missing measurement for {cmd}: {res.stderr}")
    return float(m.group(1)), int(m.group(2))


def bench_compiler(label, make_cmd, out_path, warmups=1, runs=5):
    cold_t, cold_rss = run_measured(make_cmd(out_path))
    times = []
    rss_vals = []
    for i in range(warmups + runs):
        if os.path.exists(out_path):
            os.remove(out_path)
        t, rss = run_measured(make_cmd(out_path))
        if i >= warmups:
            times.append(t)
            rss_vals.append(rss)
    out_bytes = os.path.getsize(out_path) if os.path.exists(out_path) else 0
    return {
        "compiler": label,
        "cold_s": round(cold_t, 6),
        "median_warm_s": round(statistics.median(times), 6),
        "min_s": round(min(times), 6),
        "max_s": round(max(times), 6),
        "peak_rss_kb": int(statistics.median(rss_vals)),
        "artifact_bytes": out_bytes,
    }


def make_stress_source(path, n_funcs=200):
    lines = []
    for i in range(n_funcs):
        lines.append(
            f"function stress_fn_{i}(x: int, y: int) -> int {{\n"
            f"    let a: int = (x * {(i % 17) + 3} + y) % 997\n"
            f"    let b: int = (a * 13 + x - y) % 991\n"
            f"    if a > b {{ return a + b }}\n"
            f"    return a * 2 + b\n"
            f"}}\n"
        )
    lines.append("function stress_main() -> int {\n    let acc: int = 0\n")
    for i in range(n_funcs):
        lines.append(f"    acc = (acc + stress_fn_{i}(acc, {i + 1})) % 1000003\n")
    lines.append("    return acc\n}\nprint(stress_main())\n")
    with open(path, "w") as f:
        f.write("".join(lines))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", default="")
    args = parser.parse_args()
    ensure_harness_rss()

    with tempfile.TemporaryDirectory() as tmp:
        stress_src = os.path.join(tmp, "stress_200fn.noqeri")
        make_stress_source(stress_src, n_funcs=200)
        targets = [
            ("bench_modulo", os.path.join(SCRIPT_DIR, "bench_modulo.noqeri")),
            ("bench_matrix", os.path.join(SCRIPT_DIR, "bench_matrix.noqeri")),
            ("stress_200fn", stress_src),
        ]
        results = {}
        print(f"{'Workload':<14} | {'Compiler':<24} | {'Cold (s)':<9} | {'Warm Med(s)':<11} | {'RSS (MB)':<9} | {'Out KB':<8}")
        print("-" * 92)
        for name, src in targets:
            rows = []
            specs = [
                ("Selfhost NIR -> ELF64", lambda o, s=src: [NOQERI_SH, "compile", s, o], os.path.join(tmp, f"{name}_sh.o")),
                ("C++ Host (LLVM asm)", lambda o, s=src: [NOQERI_CPP, "build", s, o, "-O3", "--backend=llvm"], os.path.join(tmp, f"{name}_llvm.s")),
                ("C++ Host (C compat)", lambda o, s=src: [NOQERI_CPP, "build", s, o, "-O3", "--backend=c"], os.path.join(tmp, f"{name}_c.s")),
            ]
            for label, fn, outp in specs:
                row = bench_compiler(label, fn, outp)
                rows.append(row)
                print(
                    f"{name:<14} | {label:<24} | {row['cold_s']:<9.4f} | {row['median_warm_s']:<11.4f} | {row['peak_rss_kb']/1024.0:<9.2f} | {row['artifact_bytes']/1024.0:<8.1f}"
                )
            results[name] = rows
        if args.json:
            with open(args.json, "w") as f:
                json.dump(results, f, indent=2)


if __name__ == "__main__":
    main()
