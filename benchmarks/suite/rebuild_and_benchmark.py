#!/usr/bin/env python3
import argparse
import json
import os
import re
import statistics
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../.."))
NOQERI_BIN = os.environ.get("NOQERI_BIN", os.path.join(ROOT_DIR, "build/noqeri"))
ZIG_BIN = os.environ.get("ZIG_BIN", "/home/antigravity/tools/zig")
CLANG_BIN = os.environ.get("CLANG_BIN", "clang")
HARNESS_RSS_SRC = os.path.join(SCRIPT_DIR, "harness_rss.c")
HARNESS_RSS_BIN = os.path.join(SCRIPT_DIR, "harness_rss")
HARNESS_TIMED = os.path.join(SCRIPT_DIR, "harness_timed.c")
INCLUDE_DIR = os.path.join(ROOT_DIR, "Include/noqeri")

COMPILE_WARMUPS = 1
COMPILE_RUNS = 3
EXEC_WARMUPS = 2
EXEC_RUNS = 5

MEASURE_RE = re.compile(r"__NQ_MEASURE__\s+wall_s=([0-9.]+)\s+maxrss_kb=(\d+)")


def ensure_harness_rss():
    if (
        not os.path.exists(HARNESS_RSS_BIN)
        or os.path.getmtime(HARNESS_RSS_SRC) > os.path.getmtime(HARNESS_RSS_BIN)
    ):
        res = subprocess.run(
            ["gcc", "-O2", HARNESS_RSS_SRC, "-o", HARNESS_RSS_BIN],
            capture_output=True,
            text=True,
        )
        if res.returncode != 0:
            raise RuntimeError(f"Failed to compile harness_rss.c:\n{res.stderr}")


def run_measured(cmd, env=None):
    res = subprocess.run(
        [HARNESS_RSS_BIN, *cmd],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        env=env,
        cwd=SCRIPT_DIR,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\nSTDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}"
        )
    m = MEASURE_RE.search(res.stderr)
    if not m:
        raise RuntimeError(f"Missing __NQ_MEASURE__ line for {' '.join(cmd)}:\n{res.stderr}")
    wall_s = float(m.group(1))
    maxrss_kb = int(m.group(2))
    out = res.stdout.strip()
    if not out:
        out = MEASURE_RE.sub("", res.stderr).strip()
    return out, wall_s, maxrss_kb


def parse_exec_output(stdout_text, wall_s):
    parts = stdout_text.split()
    checksum = None
    elapsed = wall_s
    if len(parts) >= 2:
        try:
            elapsed = float(parts[-1])
            checksum = int(parts[-2])
        except (ValueError, IndexError):
            try:
                checksum = int(parts[0])
                elapsed = float(parts[1])
            except (ValueError, IndexError):
                pass
    elif len(parts) == 1:
        try:
            checksum = int(parts[0])
        except ValueError:
            pass
    return checksum, elapsed


def fmt_ram(kb):
    if kb is None:
        return "—"
    if kb >= 1024:
        return f"{kb / 1024.0:.2f} MB"
    return f"{kb} KB"


def build_specs(src_stem, binary_suffix):
    c_bin = os.path.join(SCRIPT_DIR, f"c_{binary_suffix}")
    cpp_bin = os.path.join(SCRIPT_DIR, f"cpp_{binary_suffix}")
    rust_bin = os.path.join(SCRIPT_DIR, f"rust_{binary_suffix}")
    zig_bin = os.path.join(SCRIPT_DIR, f"zig_{binary_suffix}")
    zig_obj = os.path.join(SCRIPT_DIR, f"zig_{binary_suffix}.o")
    go_bin = os.path.join(SCRIPT_DIR, f"go_{binary_suffix}")
    nq_llvm_s = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_llvm.s")
    nq_llvm_bin = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_llvm")
    nq_c_s = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_c.s")
    nq_c_bin = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_c")
    nq_src = os.path.join(SCRIPT_DIR, f"bench_{src_stem}.noqeri")

    ext_env = os.environ.copy()
    ext_env["NOQERI_EXTERNAL_MAIN"] = "1"

    specs = [
        {
            "label": "C (gcc -O3)",
            "outputs": [c_bin],
            "compile_steps": [
                (["gcc", "-O3", "-march=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.c"), "-o", c_bin], None)
            ],
            "run_cmd": [c_bin],
        },
        {
            "label": "C++ (g++ -O3)",
            "outputs": [cpp_bin],
            "compile_steps": [
                (["g++", "-O3", "-march=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.cpp"), "-o", cpp_bin], None)
            ],
            "run_cmd": [cpp_bin],
        },
        {
            "label": "Rust (rustc -O3)",
            "outputs": [rust_bin],
            "compile_steps": [
                (["rustc", "-C", "opt-level=3", "-C", "target-cpu=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.rs"), "-o", rust_bin], None)
            ],
            "run_cmd": [rust_bin],
        },
        {
            "label": "Zig (ReleaseFast)",
            "outputs": [zig_bin, zig_obj],
            "compile_steps": [
                ([ZIG_BIN, "build-exe", "-O", "ReleaseFast", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.zig"), "--name", f"zig_{binary_suffix}"], None)
            ],
            "run_cmd": [zig_bin],
        },
        {
            "label": "Golang (go build)",
            "outputs": [go_bin],
            "compile_steps": [
                (["go", "build", "-o", go_bin, os.path.join(SCRIPT_DIR, f"bench_{src_stem}.go")], None)
            ],
            "run_cmd": [go_bin],
        },
        {
            "label": "Noqeri (LLVM AOT)",
            "outputs": [nq_llvm_s, nq_llvm_bin],
            "compile_steps": [
                ([NOQERI_BIN, "build", nq_src, nq_llvm_s, "-O3", "--backend=llvm", "--isa=avx2"], ext_env),
                ([CLANG_BIN, "-O3", "-march=native", f"-I{INCLUDE_DIR}", nq_llvm_s, HARNESS_TIMED, "-o", nq_llvm_bin], None),
            ],
            "run_cmd": [nq_llvm_bin],
        },
        {
            "label": "Noqeri (C Compat)",
            "outputs": [nq_c_s, nq_c_bin],
            "compile_steps": [
                ([NOQERI_BIN, "build", nq_src, nq_c_s, "-O3", "--backend=c"], ext_env),
                (["gcc", "-O3", "-march=native", f"-I{INCLUDE_DIR}", nq_c_s, HARNESS_TIMED, "-o", nq_c_bin], None),
            ],
            "run_cmd": [nq_c_bin],
        },
        {
            "label": "JS (Number)",
            "outputs": [],
            "compile_steps": None,
            "run_cmd": ["node", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.js")],
        },
        {
            "label": "JS (BigInt)",
            "outputs": [],
            "compile_steps": None,
            "run_cmd": ["node", os.path.join(SCRIPT_DIR, f"bench_{src_stem}_bigint.js")],
        },
    ]
    if src_stem == "modulo":
        specs.append({
            "label": "Noqeri (VM/Interp)",
            "outputs": [],
            "compile_steps": None,
            "run_cmd": [NOQERI_BIN, "run", nq_src],
        })
    return specs


WORKLOADS = [
    ("modulo", "modulo", "10,000,000 iteration modulo arithmetic", 4979997198),
    ("matrix", "matrix", "256x256 matrix multiplication with full matrix checksum", 39802911680),
    ("sort", "sorting", "2,000-element insertion sort with full order check & weighted checksum", 132721688901),
    ("image", "image", "512x512 image buffer rendering & full buffer checksum", 2199023124480),
]


def measure_compile(spec):
    if not spec["compile_steps"]:
        return None, None
    compile_times = []
    compile_rss_samples = []
    total_iters = COMPILE_WARMUPS + COMPILE_RUNS
    for idx in range(total_iters):
        for p in spec["outputs"]:
            if os.path.exists(p):
                os.remove(p)
        total_wall = 0.0
        peak_rss = 0
        for cmd, env in spec["compile_steps"]:
            _, wall_s, rss_kb = run_measured(cmd, env=env)
            total_wall += wall_s
            if rss_kb > peak_rss:
                peak_rss = rss_kb
        if idx >= COMPILE_WARMUPS:
            compile_times.append(total_wall)
            compile_rss_samples.append(peak_rss)
    return statistics.median(compile_times), int(statistics.median(compile_rss_samples))


def measure_exec(spec, expected_checksum):
    for _ in range(EXEC_WARMUPS):
        out, wall_s, _ = run_measured(spec["run_cmd"])
        cs, _ = parse_exec_output(out, wall_s)
        if cs != expected_checksum:
            raise RuntimeError(f"Checksum mismatch on warmup for {spec['label']}: {cs} != {expected_checksum}")
    times = []
    rss_list = []
    last_cs = None
    for _ in range(EXEC_RUNS):
        out, wall_s, rss_kb = run_measured(spec["run_cmd"])
        cs, elapsed = parse_exec_output(out, wall_s)
        times.append(elapsed)
        rss_list.append(rss_kb)
        last_cs = cs
    return statistics.median(times), int(statistics.median(rss_list)), last_cs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", default="", help="Optional JSON report path")
    args = parser.parse_args()

    ensure_harness_rss()

    nq_ver = subprocess.run([NOQERI_BIN, "--version"], capture_output=True, text=True).stdout.strip().splitlines()[0]
    print("=" * 104)
    print(f"NOQERI MULTI-LANGUAGE BENCHMARK SUITE ({nq_ver})")
    print(f"Compile: {COMPILE_WARMUPS} warmup + {COMPILE_RUNS} runs (median) | Exec: {EXEC_WARMUPS} warmups + {EXEC_RUNS} runs (median) | RAM: kernel ru_maxrss")
    print("=" * 104)

    report = {"noqeri_version": nq_ver, "workloads": {}}

    for src_stem, name, description, expected_cs in WORKLOADS:
        print(f"\n### Workload: {name.upper()} ({description})")
        print(f"Expected Checksum: {expected_cs}")
        print(
            f"{'Implementation':<22} | {'Exec Time (s)':<13} | {'Exec RAM':<10} | {'Compile (s)':<11} | {'Compile RAM':<11} | {'Checksum':<14} | {'Status'}"
        )
        print("-" * 104)

        rows = []
        for spec in build_specs(src_stem, name):
            comp_s, comp_kb = measure_compile(spec)
            exec_s, exec_kb, cs = measure_exec(spec, expected_cs)
            verified = cs == expected_cs
            status = "PASS" if verified else f"MISMATCH ({cs})"
            comp_s_str = f"{comp_s:.4f}" if comp_s is not None else ("— (Interp)" if "VM" in spec["label"] else "— (JIT)")
            comp_kb_str = fmt_ram(comp_kb)
            exec_kb_str = fmt_ram(exec_kb)
            print(
                f"{spec['label']:<22} | {exec_s:<13.6f} | {exec_kb_str:<10} | {comp_s_str:<11} | {comp_kb_str:<11} | {str(cs):<14} | {status}"
            )
            rows.append({
                "implementation": spec["label"],
                "exec_seconds": round(exec_s, 6),
                "exec_maxrss_kb": exec_kb,
                "compile_seconds": round(comp_s, 6) if comp_s is not None else None,
                "compile_maxrss_kb": comp_kb,
                "checksum": cs,
                "status": status,
            })
        report["workloads"][name] = rows

    if args.json:
        with open(args.json, "w") as f:
            json.dump(report, f, indent=2)


if __name__ == "__main__":
    main()
