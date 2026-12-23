#!/usr/bin/env python3
"""Local §11 five-run median gate for the LLVM-AOT benchmark suite."""
from __future__ import annotations

import argparse
import json
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SUITE = Path(__file__).resolve().parent
# Keep BASELINES_BY_ISA synced with the target runner class so noisy container
# jitter or CPU SKU drift does not trip CI regressions falsely.
BASELINES_BY_ISA = {
    "avx2": {"modulo": 0.007266, "matrix": 0.008265, "sorting": 0.000858, "image": 0.001524},
    "avx512": {"modulo": 0.007266, "matrix": 0.008265, "sorting": 0.000858, "image": 0.001524},
    "avx10": {"modulo": 0.007266, "matrix": 0.008265, "sorting": 0.000858, "image": 0.001524},
    "generic": {"modulo": 0.012500, "matrix": 0.013000, "sorting": 0.000858, "image": 0.001750},
    "sse2": {"modulo": 0.012500, "matrix": 0.013000, "sorting": 0.000858, "image": 0.001750},
    "sse4.2": {"modulo": 0.012500, "matrix": 0.013000, "sorting": 0.000858, "image": 0.001750},
}
CHECKSUMS = {"modulo": 4979997198, "matrix": 39802911680, "sorting": 132721688901, "image": 2199023124480}


def detect_default_isa() -> str:
    machine = platform.machine().lower()
    if machine in ("x86_64", "amd64"):
        cpuinfo = Path("/proc/cpuinfo")
        if cpuinfo.exists():
            flags = cpuinfo.read_text(encoding="utf-8", errors="ignore")
            if " avx2 " in flags or " avx2\n" in flags:
                return "avx2"
            if " sse4_2 " in flags:
                return "sse4.2"
        return "generic"
    if machine in ("aarch64", "arm64"):
        return "neon"
    return "generic"


def run(command: list[str], env: dict[str, str] | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(command, cwd=ROOT, text=True, capture_output=True, check=False, env=env)


def parse_result(output: str) -> tuple[int | None, float | None]:
    tokens = output.strip().split()
    if len(tokens) < 2:
        return None, None
    try:
        return int(tokens[-2]), float(tokens[-1])
    except ValueError:
        return None, None


def compiler_available() -> tuple[str | None, str | None, str | None]:
    default_binary = ROOT / "build" / ("noqeri.exe" if os.name == "nt" else "noqeri")
    noqeri = os.environ.get("NOQERI_BIN") or str(default_binary)
    llvm = os.environ.get("NOQERI_LLVM") or shutil.which("clang")
    if not Path(noqeri).exists():
        return None, None, "Noqeri compiler not found; set NOQERI_BIN"
    if not llvm:
        return None, None, "clang/LLVM not found; set NOQERI_LLVM"
    return noqeri, llvm, None


def qualify(binary_dir: Path, noqeri: str, llvm: str, isa: str) -> tuple[dict[str, object], list[str]]:
    results: dict[str, object] = {}
    failures: list[str] = []
    baselines = BASELINES_BY_ISA.get(isa, BASELINES_BY_ISA["generic"])
    with tempfile.TemporaryDirectory(prefix="noqeri-median-gate-") as temporary:
        output_dir = Path(temporary)
        for workload in CHECKSUMS:
            source_name = "sort" if workload == "sorting" else workload
            source = SUITE / f"bench_{source_name}.noqeri"
            assembly = output_dir / f"{workload}.s"
            binary = binary_dir / f"noqeri_{workload}_llvm{'.exe' if os.name == 'nt' else ''}"
            build_env = os.environ.copy()
            build_env["NOQERI_EXTERNAL_MAIN"] = "1"
            build = run([noqeri, "build", str(source), str(assembly), "-O3", "--backend=llvm", f"--isa={isa}"], build_env)
            if build.returncode != 0:
                raise RuntimeError(f"LLVM build failed for {workload} (isa={isa}): {build.stderr.strip()}")
            link_flags = [llvm, "-O3"]
            if isa in ("avx2", "avx512", "avx10"):
                link_flags.append("-march=native")
            link_flags.extend([f"-I{ROOT / 'Include/noqeri'}", str(assembly), str(SUITE / "harness_timed.c"), "-o", str(binary)])
            link = run(link_flags)
            if link.returncode != 0:
                raise RuntimeError(f"benchmark link failed for {workload}: {link.stderr.strip()}")
            for _ in range(2):
                if run([str(binary)]).returncode != 0:
                    raise RuntimeError(f"warmup failed for {workload}")
            times: list[float] = []
            checksums: list[int | None] = []
            for _ in range(5):
                started = time.perf_counter()
                measured = run([str(binary)])
                wall = time.perf_counter() - started
                if measured.returncode != 0:
                    raise RuntimeError(f"timed run failed for {workload}")
                checksum, internal = parse_result(measured.stdout)
                checksums.append(checksum)
                if checksum != CHECKSUMS[workload]:
                    raise RuntimeError(f"checksum mismatch for {workload}: {checksum} != {CHECKSUMS[workload]}")
                times.append(internal if internal is not None else wall)
            median = statistics.median(times)
            baseline = baselines.get(workload)
            regression = baseline is not None and median > baseline * 1.02
            matrix_target = (median <= baselines["matrix"] * 0.98) if (workload == "matrix" and baselines.get("matrix")) else None
            results[workload] = {
                "status": "fail" if regression else "pass",
                "isa": isa,
                "checksum": checksums[-1],
                "checksums": checksums,
                "expected_checksum": CHECKSUMS[workload],
                "checksum_ok": all(value == CHECKSUMS[workload] for value in checksums),
                "runs": times,
                "median_seconds": median,
                "baseline_seconds": baseline,
                "regression_over_2_percent": regression,
                "matrix_d1_target": matrix_target,
            }
            if regression:
                failures.append(f"{workload} regressed by more than 2% (isa={isa}: {median:.6f}s > {baseline * 1.02:.6f}s)")
    return results, failures


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", default="benchmarks/suite/median-gate-report.json")
    parser.add_argument("--binary-dir", default="benchmarks/suite")
    parser.add_argument("--isa", default="auto", help="Target ISA profile (auto, generic, sse2, sse4.2, avx2, avx512, avx10, neon)")
    parser.add_argument("--require-llvm", action="store_true")
    args = parser.parse_args()
    isa = detect_default_isa() if args.isa == "auto" else args.isa
    noqeri, llvm, reason = compiler_available()
    report: dict[str, object] = {"schema": 1, "isa": isa, "runs": 5, "warmups": 2, "regression_limit": 0.02, "llvm": "untested", "cuda": "untested", "workloads": {}}
    if reason:
        report["reason"] = reason
        Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"UNTESTED LLVM-AOT: {reason}")
        return 2 if args.require_llvm else 0
    try:
        report["llvm"] = "qualified"
        workloads, failures = qualify(Path(args.binary_dir), noqeri, llvm, isa)
        report["workloads"] = workloads
        if failures:
            report["llvm"] = "failed"
            report["failures"] = failures
            report["error"] = "; ".join(failures)
            Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
            print(json.dumps(report, indent=2))
            print(f"FAIL: {report['error']}", file=sys.stderr)
            return 1
    except RuntimeError as error:
        report["llvm"] = "failed"
        report["error"] = str(error)
        Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

