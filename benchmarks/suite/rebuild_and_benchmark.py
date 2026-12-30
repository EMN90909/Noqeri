#!/usr/bin/env python3
import argparse
import hashlib
import datetime
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../.."))
NOQERI_BIN = os.environ.get("NOQERI_BIN", os.path.join(ROOT_DIR, "build/noqeri"))
NOQERI_SELFHOST_BIN = os.environ.get(
    "NOQERI_SELFHOST_BIN",
    os.path.join(ROOT_DIR, "build-selfhost-native/noqeri-stage4-native"),
)
NOQERI_SHLITE_BIN = os.environ.get(
    "NOQERI_SHLITE_BIN",
    os.path.join(ROOT_DIR, "build-selfhost-native/noqeri-shlite"),
)
ZIG_BIN = os.environ.get("ZIG_BIN", "/home/antigravity/tools/zig")
CLANG_BIN = os.environ.get("CLANG_BIN", "clang")
HARNESS_RSS_SRC = os.path.join(SCRIPT_DIR, "harness_rss.c")
HARNESS_RSS_BIN = os.path.join(SCRIPT_DIR, "harness_rss")
HARNESS_TIMED = os.path.join(SCRIPT_DIR, "harness_timed.c")
SELFHOST_APP_RT = os.path.join(ROOT_DIR, "Runtime/native/selfhost_app_rt.c")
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


def tool_exists(name_or_path):
    if os.path.isabs(name_or_path) or os.sep in name_or_path:
        return os.path.exists(name_or_path) and os.access(name_or_path, os.X_OK)
    return shutil.which(name_or_path) is not None


def command_version(tool):
    if not tool_exists(tool):
        return None
    flag = "version" if os.path.basename(tool) in ("go", "zig") else "--version"
    try:
        result = subprocess.run([tool, flag], capture_output=True, text=True, timeout=10)
        return (result.stdout or result.stderr).strip().splitlines()[0] if result.returncode == 0 else None
    except (OSError, subprocess.TimeoutExpired, IndexError):
        return None


def fingerprint(path):
    if not os.path.isfile(path):
        return None
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def collect_environment_info():
    cpu_model = platform.processor() or "unknown"
    try:
        with open("/proc/cpuinfo", "r") as f:
            for line in f:
                if line.startswith("model name"):
                    cpu_model = line.split(":", 1)[1].strip()
                    break
    except OSError:
        pass
    info = {
        "os": f"{platform.system()} {platform.release()}",
        "arch": platform.machine(),
        "cpu": cpu_model,
        "cpu_count": os.cpu_count(),
        "noqeri_cpp_bin": NOQERI_BIN,
        "noqeri_selfhost_bin": NOQERI_SELFHOST_BIN if tool_exists(NOQERI_SELFHOST_BIN) else None,
        "noqeri_cpp_size_bytes": os.path.getsize(NOQERI_BIN) if os.path.exists(NOQERI_BIN) else None,
        "noqeri_selfhost_size_bytes": os.path.getsize(NOQERI_SELFHOST_BIN) if os.path.exists(NOQERI_SELFHOST_BIN) else None,
    }
    info.update({
        "utc_timestamp": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "git_commit": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT_DIR, text=True).strip(),
        "git_dirty": bool(subprocess.check_output(["git", "status", "--porcelain", "--untracked-files=no"], cwd=ROOT_DIR, text=True).strip()),
        "runner": {k: os.environ.get(k) for k in ("RUNNER_OS", "RUNNER_ARCH", "ImageOS", "ImageVersion", "GITHUB_RUN_ID", "GITHUB_SHA")},
        "tool_versions": {tool: command_version(tool) for tool in ("gcc", "g++", "rustc", "go", "node", "python3", "nim", ZIG_BIN, CLANG_BIN, NOQERI_BIN, NOQERI_SELFHOST_BIN, NOQERI_SHLITE_BIN)},
        "compiler_sha256": {name: fingerprint(path) for name, path in (("legacy", NOQERI_BIN), ("selfhost", NOQERI_SELFHOST_BIN), ("shlite", NOQERI_SHLITE_BIN))},
    })
    return info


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
    nq_sh_o = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_selfhost.o")
    nq_sh_bin = os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_selfhost")
    nq_src = os.path.join(SCRIPT_DIR, f"bench_{src_stem}.noqeri")

    ext_env = os.environ.copy()
    ext_env["NOQERI_EXTERNAL_MAIN"] = "1"

    specs = [
        {
            "label": "C (gcc -O3)",
            "requires": ["gcc"],
            "binary": c_bin,
            "outputs": [c_bin],
            "compile_steps": [
                (["gcc", "-O3", "-march=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.c"), "-o", c_bin], None)
            ],
            "run_cmd": [c_bin],
        },
        {
            "label": "C++ (g++ -O3)",
            "requires": ["g++"],
            "binary": cpp_bin,
            "outputs": [cpp_bin],
            "compile_steps": [
                (["g++", "-O3", "-march=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.cpp"), "-o", cpp_bin], None)
            ],
            "run_cmd": [cpp_bin],
        },
        {
            "label": "Rust (rustc -O3)",
            "requires": ["rustc"],
            "binary": rust_bin,
            "outputs": [rust_bin],
            "compile_steps": [
                (["rustc", "-C", "opt-level=3", "-C", "target-cpu=native", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.rs"), "-o", rust_bin], None)
            ],
            "run_cmd": [rust_bin],
        },
        {
            "label": "Zig (ReleaseFast)",
            "requires": [ZIG_BIN],
            "binary": zig_bin,
            "outputs": [zig_bin, zig_obj],
            "compile_steps": [
                ([ZIG_BIN, "build-exe", "-O", "ReleaseFast", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.zig"), "--name", f"zig_{binary_suffix}"], None)
            ],
            "run_cmd": [zig_bin],
        },
        {
            "label": "Golang (go build)",
            "requires": ["go"],
            "binary": go_bin,
            "outputs": [go_bin],
            "compile_steps": [
                (["go", "build", "-o", go_bin, os.path.join(SCRIPT_DIR, f"bench_{src_stem}.go")], None)
            ],
            "run_cmd": [go_bin],
        },
        {
            "label": "Noqeri (LLVM AOT)",
            "requires": [NOQERI_BIN],
            "binary": nq_llvm_bin,
            "outputs": [nq_llvm_s, nq_llvm_bin],
            "compile_steps": [
                ([NOQERI_BIN, "build-exe", nq_src, nq_llvm_bin, "-O3", "--backend=llvm", "--isa=avx2", "--freestanding"], None),
            ] if src_stem == "boot" else [
                ([NOQERI_BIN, "build", nq_src, nq_llvm_s, "-O3", "--backend=llvm", "--isa=avx2"], ext_env),
                (["gcc", "-O3", "-march=native", f"-I{INCLUDE_DIR}", nq_llvm_s, HARNESS_TIMED, "-o", nq_llvm_bin], None),
            ],
            "run_cmd": [nq_llvm_bin],
        },
        {
            "label": "Noqeri (C Compat)",
            "requires": [NOQERI_BIN],
            "binary": nq_c_bin,
            "outputs": [nq_c_s, nq_c_bin],
            "compile_steps": [
                ([NOQERI_BIN, "build-exe", nq_src, nq_c_bin, "-O3", "--backend=c", "--freestanding"], None),
            ] if src_stem == "boot" else [
                ([NOQERI_BIN, "build", nq_src, nq_c_s, "-O3", "--backend=c"], ext_env),
                (["gcc", "-O3", "-march=native", f"-I{INCLUDE_DIR}", nq_c_s, HARNESS_TIMED, "-o", nq_c_bin], None),
            ],
            "run_cmd": [nq_c_bin],
        },
        {
            "label": "Noqeri (Selfhost NIR)",
            "requires": [NOQERI_SELFHOST_BIN],
            "binary": nq_sh_bin,
            "outputs": [nq_sh_o, nq_sh_bin],
            "compile_steps": (
                [([NOQERI_SELFHOST_BIN, "build-exe", "--freestanding", nq_src, "-o", nq_sh_bin], None)]
                if src_stem == "boot"
                else [
                    ([NOQERI_SELFHOST_BIN, "compile", nq_src, nq_sh_o], None),
                    (["gcc", "-O2", "-no-pie", "-z", "noexecstack", "-DNQ_APP_BENCH_TIMED", SELFHOST_APP_RT, nq_sh_o, "-lpthread", "-lm", "-o", nq_sh_bin], None),
                ]
            ),
            "run_cmd": [nq_sh_bin],
        },
        {
            "label": "Noqeri (SH LLVM)",
            "requires": [NOQERI_SELFHOST_BIN, CLANG_BIN],
            "binary": os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm"),
            "outputs": [
                os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm.ll"),
                os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm"),
            ],
            "compile_steps": (
                [
                    ([NOQERI_SELFHOST_BIN, "compile-llvm", nq_src, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm.ll")], None),
                    ([CLANG_BIN, "-O3", "-march=native", "-Wno-override-module", SELFHOST_APP_RT, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm.ll"), "-lpthread", "-lm", "-o", os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm")], None),
                ]
                if src_stem == "boot"
                else [
                    ([NOQERI_SELFHOST_BIN, "compile-llvm", nq_src, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm.ll")], None),
                    ([CLANG_BIN, "-O3", "-march=native", "-Wno-override-module", "-DNQ_APP_BENCH_TIMED", SELFHOST_APP_RT, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm.ll"), "-lpthread", "-lm", "-o", os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm")], None),
                ]
            ),
            "run_cmd": [os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shllvm")],
        },
        {
            "label": "Noqeri (SH Lite)",
            "requires": [NOQERI_SHLITE_BIN if os.path.exists(NOQERI_SHLITE_BIN) else NOQERI_SELFHOST_BIN],
            "binary": os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite"),
            "outputs": [
                os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite.o"),
                os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite"),
            ],
            "compile_steps": (
                [([NOQERI_SHLITE_BIN, "build-exe", "--freestanding", nq_src, "-o", os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite")] if os.path.exists(NOQERI_SHLITE_BIN) else [NOQERI_SELFHOST_BIN, "shlite", "build-exe", "--freestanding", nq_src, "-o", os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite")], None)]
                if src_stem == "boot"
                else [
                    ([NOQERI_SHLITE_BIN, "compile", nq_src, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite.o")] if os.path.exists(NOQERI_SHLITE_BIN) else [NOQERI_SELFHOST_BIN, "shlite", "compile", nq_src, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite.o")], None),
                    (["gcc", "-O2", "-no-pie", "-z", "noexecstack", "-DNQ_APP_BENCH_TIMED", SELFHOST_APP_RT, os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite.o"), "-lpthread", "-lm", "-o", os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite")], None),
                ]
            ),
            "run_cmd": [os.path.join(SCRIPT_DIR, f"noqeri_{binary_suffix}_shlite")],
        },
        {
            "label": "JS (Number)",
            "requires": ["node"],
            "binary": None,
            "outputs": [],
            "compile_steps": None,
            "run_cmd": ["node", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.js")],
        },
        {
            "label": "Nim (nim -d:release)",
            "requires": ["nim"],
            "binary": os.path.join(SCRIPT_DIR, f"nim_{binary_suffix}"),
            "outputs": [os.path.join(SCRIPT_DIR, f"nim_{binary_suffix}")],
            "compile_steps": [
                (["nim", "c", "-d:release", "--opt:speed", "--hints:off", "--warnings:off", "--passC:-march=native", f"-o:{os.path.join(SCRIPT_DIR, f'nim_{binary_suffix}')}", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.nim")], None)
            ],
            "run_cmd": [os.path.join(SCRIPT_DIR, f"nim_{binary_suffix}")],
        },
        {
            "label": "Python 3 (CPython)",
            "requires": ["python3"],
            "binary": None,
            "outputs": [],
            "compile_steps": None,
            "run_cmd": ["python3", os.path.join(SCRIPT_DIR, f"bench_{src_stem}.py")],
            "warmups": 1 if "heavy" in src_stem or src_stem == "bandwidth" else EXEC_WARMUPS,
            "runs": 2 if "heavy" in src_stem or src_stem == "bandwidth" else EXEC_RUNS,
        },
    ]
    bigint_path = os.path.join(SCRIPT_DIR, f"bench_{src_stem}_bigint.js")
    if os.path.exists(bigint_path):
        specs.append({
            "label": "JS (BigInt)",
            "requires": ["node"],
            "binary": None,
            "outputs": [],
            "compile_steps": None,
            "run_cmd": ["node", bigint_path],
        })
    if src_stem == "modulo":
        specs.append({
            "label": "Noqeri (VM/Interp)",
            "requires": [NOQERI_BIN],
            "binary": None,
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

EXTENDED_WORKLOADS = [
    ("boot", "boot", "Cold-start process warmup/boot time & baseline RSS", 0),
    ("bandwidth", "bandwidth", "64 MiB (8,388,608 x i64) streaming fill + transform + sum (256 MiB traffic)", 12578678168),
    ("modulo_heavy", "modulo_heavy", "100,000,000 iteration modulo arithmetic (10x heavy)", 49799997983),
    ("matrix_heavy", "matrix_heavy", "512x512 matrix multiplication (8x heavy)", 317867008256),
    ("sort_heavy", "sort_heavy", "8,000-element insertion sort (16x heavy)", 2135401616236),
    ("image_heavy", "image_heavy", "1024x1024 image buffer rendering (4x heavy)", 8796092497920),
]


def measure_compile(spec):
    if not spec["compile_steps"]:
        return None, None, []
    samples = []
    compile_times = []
    compile_rss_samples = []
    total_iters = COMPILE_WARMUPS + COMPILE_RUNS
    for idx in range(total_iters):
        for p in spec["outputs"]:
            if os.path.exists(p):
                os.remove(p)
        total_wall = 0.0
        peak_rss = 0
        step_samples = []
        for cmd, env in spec["compile_steps"]:
            _, wall_s, rss_kb = run_measured(cmd, env=env)
            total_wall += wall_s
            step_samples.append({"argv": cmd, "wall_seconds": wall_s, "maxrss_kb": rss_kb})
            if rss_kb > peak_rss:
                peak_rss = rss_kb
        samples.append({"warmup": idx < COMPILE_WARMUPS, "wall_seconds": total_wall, "maxrss_kb": peak_rss, "steps": step_samples})
        if idx >= COMPILE_WARMUPS:
            compile_times.append(total_wall)
            compile_rss_samples.append(peak_rss)
    return statistics.median(compile_times), int(statistics.median(compile_rss_samples)), samples


def measure_exec(spec, expected_checksum, use_wall=False):
    warmups = spec.get("warmups", EXEC_WARMUPS)
    runs = spec.get("runs", EXEC_RUNS)
    times = []
    rss_list = []
    samples = []
    for idx in range(warmups + runs):
        out, wall_s, rss_kb = run_measured(spec["run_cmd"])
        cs, elapsed = parse_exec_output(out, wall_s)
        if use_wall and cs is None and not out.strip():
            cs = 0
        if cs != expected_checksum:
            raise RuntimeError(f"Checksum mismatch in {spec['label']} sample {idx}: {cs} != {expected_checksum}")
        if elapsed <= 0 or wall_s <= 0:
            raise RuntimeError(f"Invalid timing in {spec['label']} sample {idx}")
        measured = wall_s if use_wall else elapsed
        samples.append({"warmup": idx < warmups, "wall_seconds": wall_s,
                        "reported_seconds": elapsed, "selected_seconds": measured,
                        "maxrss_kb": rss_kb, "checksum": cs, "stdout": out})
        if idx >= warmups:
            times.append(measured)
            rss_list.append(rss_kb)
    return statistics.median(times), int(statistics.median(rss_list)), expected_checksum, samples


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", default="", help="Optional JSON report path")
    parser.add_argument("--suite", choices=["standard", "extended", "all"], default="all", help="Which workloads to run")
    parser.add_argument("--workloads", default="", help="Optional comma-separated workload names")
    parser.add_argument("--skip-missing", action="store_true", help="Skip benchmark specs whose compiler/runtime binary is not installed")
    parser.add_argument("--implementation", action="append", default=[], help="Exact implementation label; repeat to select multiple")
    args = parser.parse_args()

    ensure_harness_rss()

    ver_bin = NOQERI_SELFHOST_BIN if os.path.exists(NOQERI_SELFHOST_BIN) else NOQERI_BIN
    nq_ver = subprocess.run([ver_bin, "--version"], capture_output=True, text=True).stdout.strip().splitlines()[0]
    env_info = collect_environment_info()
    print("=" * 116, flush=True)
    print(f"NOQERI MULTI-LANGUAGE BENCHMARK SUITE ({nq_ver})", flush=True)
    print(f"Host: {env_info['os']} ({env_info['arch']}) | CPU: {env_info['cpu']} x{env_info['cpu_count']}", flush=True)
    print(f"Compile: {COMPILE_WARMUPS} warmup + {COMPILE_RUNS} runs (median) | Exec: {EXEC_WARMUPS} warmups + {EXEC_RUNS} runs (median) | RAM: kernel ru_maxrss", flush=True)
    print("=" * 116, flush=True)

    report = {"schema_version": 2, "noqeri_version": nq_ver, "environment": env_info,
              "methodology": {"compile_warmups": COMPILE_WARMUPS, "compile_runs": COMPILE_RUNS,
                              "exec_warmups_default": EXEC_WARMUPS, "exec_runs_default": EXEC_RUNS,
                              "timing": "kernel/process reported seconds except boot uses process wall seconds; both recorded",
                              "rss": "wait4 ru_maxrss in KiB; median per-process peak; compile peak=max across sequential steps",
                              "aggregation": "median, all checksums validated", "argv": sys.argv[1:]},
              "workload_metadata": {}, "workloads": {}}
    selected = (
        WORKLOADS if args.suite == "standard"
        else EXTENDED_WORKLOADS if args.suite == "extended"
        else WORKLOADS + EXTENDED_WORKLOADS
    )
    if args.workloads:
        wanted = {w.strip() for w in args.workloads.split(",") if w.strip()}
        selected = [w for w in (WORKLOADS + EXTENDED_WORKLOADS) if w[1] in wanted]

    if not selected:
        parser.error("no requested workloads matched")
    if args.implementation:
        known = {spec["label"] for stem, name, _, _ in selected for spec in build_specs(stem, name)}
        unknown = set(args.implementation) - known
        if unknown:
            parser.error(f"unknown implementation labels: {sorted(unknown)}")

    for src_stem, name, description, expected_cs in selected:
        report["workload_metadata"][name] = {"description": description, "expected_checksum": expected_cs,
                                             "sources_sha256": {p: fingerprint(os.path.join(SCRIPT_DIR, p)) for p in sorted(os.listdir(SCRIPT_DIR)) if p.startswith(f"bench_{src_stem}.")}}
        print(f"\n### Workload: {name.upper()} ({description})", flush=True)
        print(f"Expected Checksum: {expected_cs}", flush=True)
        print(
            f"{'Implementation':<22} | {'Exec Time (s)':<13} | {'Exec RAM':<10} | {'Compile (s)':<11} | {'Compile RAM':<11} | {'Bin KB':<8} | {'Status'}"
            + (" | BW (GB/s)" if name == "bandwidth" else ""),
            flush=True,
        )
        print("-" * (124 if name == "bandwidth" else 112), flush=True)

        rows = []
        for spec in build_specs(src_stem, name):
            if args.implementation and spec["label"] not in args.implementation:
                continue
            missing = [req for req in spec.get("requires", []) if not tool_exists(req)]
            if missing:
                if args.skip_missing:
                    print(f"{spec['label']:<22} | {'—':<13} | {'—':<10} | {'—':<11} | {'—':<11} | {'—':<8} | SKIPPED (missing {', '.join(missing)})", flush=True)
                    rows.append({"implementation": spec["label"], "status": f"SKIPPED (missing {', '.join(missing)})"})
                    continue
                raise RuntimeError(f"Missing required tool(s) for {spec['label']}: {', '.join(missing)}")
            comp_s, comp_kb, compile_samples = measure_compile(spec)
            exec_s, exec_kb, cs, exec_samples = measure_exec(spec, expected_cs, use_wall=(name == "boot"))
            bin_path = spec.get("binary")
            bin_bytes = os.path.getsize(bin_path) if (bin_path and os.path.exists(bin_path)) else None
            bin_kb_str = f"{bin_bytes / 1024.0:.1f}" if bin_bytes is not None else "—"
            verified = cs == expected_cs
            status = "PASS" if verified else f"MISMATCH ({cs})"
            comp_s_str = f"{comp_s:.4f}" if comp_s is not None else ("— (Interp)" if "VM" in spec["label"] else "— (JIT)")
            comp_kb_str = fmt_ram(comp_kb)
            exec_kb_str = fmt_ram(exec_kb)
            bw_gbs = (0.268435456 / exec_s) if (name == "bandwidth" and exec_s > 0) else None
            bw_str = f" | {bw_gbs:.2f} GB/s" if bw_gbs is not None else ""
            print(
                f"{spec['label']:<22} | {exec_s:<13.6f} | {exec_kb_str:<10} | {comp_s_str:<11} | {comp_kb_str:<11} | {bin_kb_str:<8} | {status}{bw_str}",
                flush=True,
            )
            row = {
                "implementation": spec["label"],
                "exec_seconds": round(exec_s, 6),
                "exec_maxrss_kb": exec_kb,
                "compile_seconds": round(comp_s, 6) if comp_s is not None else None,
                "compile_maxrss_kb": comp_kb,
                "binary_bytes": bin_bytes,
                "checksum": cs,
                "status": status,
                "run_argv": spec["run_cmd"],
                "compile_argv": [{"argv": cmd, "overrides": {"NOQERI_EXTERNAL_MAIN": env["NOQERI_EXTERNAL_MAIN"]} if env and "NOQERI_EXTERNAL_MAIN" in env else {}} for cmd, env in (spec["compile_steps"] or [])],
                "compile_samples": compile_samples,
                "execution_samples": exec_samples,
                "exec_warmups": spec.get("warmups", EXEC_WARMUPS),
                "exec_runs": spec.get("runs", EXEC_RUNS),
                "artifact_sha256": fingerprint(bin_path) if bin_path else None,
            }
            if bw_gbs is not None:
                row["bandwidth_gbs"] = round(bw_gbs, 2)
            rows.append(row)
        report["workloads"][name] = rows

    if args.json:
        with open(args.json, "w") as f:
            json.dump(report, f, indent=2)


if __name__ == "__main__":
    main()
