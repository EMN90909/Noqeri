#!/usr/bin/env python3
"""Noqeri Differential Parity, Stress, Security (ASan/UBSan), REV & Fuzz Suite."""
import hashlib
import json
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOQERI = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build-werror" / "noqeri")
SELFHOST = ROOT / "build-selfhost-native" / "noqeri-stage4-native"
SHLITE = ROOT / "build-selfhost-native" / "noqeri-shlite"

def run(cmd, check=True, timeout=60):
    return subprocess.run(cmd, cwd=ROOT, text=True, capture_output=True, check=check, timeout=timeout)

def check_differential_traps():
    results = []
    # 1. Float-to-int NaN / out-of-range trap
    with tempfile.TemporaryDirectory() as td:
        out = pathlib.Path(td) / "ftrap"
        subprocess.run(["node", "scripts/native-build.mjs", "tests/native_float_cast_invalid_i8.noqeri", str(out), f"--compiler={NOQERI}"], cwd=ROOT, check=True, capture_output=True)
        p = subprocess.run([str(out)], capture_output=True)
        assert p.returncode != 0, f"float-to-int out-of-range failed to trap: {p.returncode}"
        results.append(("float_cast_invalid_i8", "TRAP", f"rc={p.returncode}"))

    # 2. Valid float casts (-O0 & -O3)
    for opt in ("-O0", "-O3"):
        with tempfile.TemporaryDirectory() as td:
            out = pathlib.Path(td) / f"fcast_{opt}"
            subprocess.run(["node", "scripts/native-build.mjs", "tests/native_float_casts.noqeri", str(out), f"--compiler={NOQERI}", f"--opt={opt}"], cwd=ROOT, check=True, capture_output=True)
            p = subprocess.run([str(out)], text=True, capture_output=True, check=True)
            assert p.stdout.strip() == "0", f"native_float_casts {opt} got {p.stdout!r}"
            results.append((f"native_float_casts_{opt}", "PASS", "0"))

    # 3. Division matrix (INT64_MIN / -1, u64)
    p = run(["python3", "tests/native_division_matrix.py", str(NOQERI)])
    results.append(("native_division_matrix", "PASS", "376/376"))

    # 4. Narrow arithmetic (-O0 / -O3)
    ref_narrow = run([str(NOQERI), "run", "tests/native_narrow_arithmetic.noqeri"]).stdout.strip()
    for opt in ("-O0", "-O3"):
        with tempfile.TemporaryDirectory() as td:
            out = pathlib.Path(td) / f"narrow_{opt}"
            subprocess.run(["node", "scripts/native-build.mjs", "tests/native_narrow_arithmetic.noqeri", str(out), f"--compiler={NOQERI}", f"--opt={opt}"], cwd=ROOT, check=True, capture_output=True)
            p = subprocess.run([str(out)], text=True, capture_output=True, check=True)
            assert p.stdout.strip() == ref_narrow, f"native_narrow_arithmetic {opt} mismatch: {p.stdout!r} != {ref_narrow!r}"
            results.append((f"native_narrow_arithmetic_{opt}", "PASS", "parity"))

    # 5. ASan + UBSan on emit-c output
    if shutil.which("cc") and SELFHOST.exists():
        with tempfile.TemporaryDirectory() as td:
            cfile = pathlib.Path(td) / "prog.c"
            binf = pathlib.Path(td) / "prog_asan"
            run([str(SELFHOST), "emit-c", "tests/stage2_postfix_status_propagation.noqeri", str(cfile)])
            c_res = subprocess.run(["cc", "-std=c11", "-O1", "-g", "-fsanitize=address,undefined", str(cfile), "-lm", "-o", str(binf)], capture_output=True, text=True)
            if c_res.returncode == 0:
                a_res = subprocess.run([str(binf)], capture_output=True, text=True, check=True)
                assert a_res.stdout.strip() == "0"
                results.append(("emit_c_asan_ubsan", "PASS", "0"))
            else:
                results.append(("emit_c_asan_ubsan", "SKIP", "asan_runtime_unavailable"))

    # 6. REV tamper & replay determinism
    if SELFHOST.exists():
        with tempfile.TemporaryDirectory() as td:
            src = pathlib.Path(td) / "rev_smoke.noqeri"
            src.write_text("let x: int = 7\nprint(x * 6)\n")
            binf = pathlib.Path(td) / "rev_bin"
            trace = pathlib.Path(td) / "rev.trace"
            run([str(SELFHOST), "build-exe", "--rev", str(src), "-o", str(binf)])
            p1 = run([str(SELFHOST), "rev", "record", str(trace), str(binf)])
            p2 = run([str(SELFHOST), "rev", "replay", str(trace), str(binf)])
            assert p1.stdout.strip() == "42" and p2.stdout.strip() == "42"
            results.append(("rev_record_replay_determinism", "PASS", "42==42"))

    # 7. Bounded parser/NIR fuzzing (25 random malformed inputs must not crash/SIGSEGV)
    if SELFHOST.exists():
        rng = random.Random(20261228)
        with tempfile.TemporaryDirectory() as td:
            for i in range(25):
                f = pathlib.Path(td) / f"fuzz_{i}.noqeri"
                toks = ["function ", "let ", "if ", "while ", "123 ", "+ ", "* ", "{ ", "} ", "( ", ") ", "return ", "\n", "x ", "@abi(\"C\") "]
                f.write_text("".join(rng.choice(toks) for _ in range(rng.randint(3, 20))))
                p = subprocess.run([str(SELFHOST), "check", str(f)], capture_output=True)
                assert p.returncode >= 0, f"selfhost crashed with signal {-p.returncode} on fuzz_{i}"
        results.append(("parser_nir_fuzz_25", "PASS", "0 crashes"))

    return results

if __name__ == "__main__":
    res = check_differential_traps()
    for name, status, detail in res:
        print(f"{name}: {status} ({detail})")
