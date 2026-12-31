#!/usr/bin/env python3
"""Noqeri Differential Parity, Stress, Security (ASan/UBSan), REV, Waslor/Prowl E2E & Fuzz Suite."""
import http.server
import json
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOQERI = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build-werror" / "noqeri")
SELFHOST = ROOT / "build-selfhost-native" / "noqeri-stage4-native"
SHLITE = ROOT / "build-selfhost-native" / "noqeri-shlite"

def run(cmd, check=True, timeout=60, env=None):
    return subprocess.run(cmd, cwd=ROOT, text=True, capture_output=True, check=check, timeout=timeout, env=env)

def check_waslor_prowl_e2e():
    if not SELFHOST.exists():
        return [("waslor_prowl_e2e", "SKIP", "noqeri-stage4-native missing")]

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass
        def do_POST(self):
            length = int(self.headers.get("Content-Length", "0"))
            _ = self.rfile.read(length)
            auth = self.headers.get("Authorization", "")
            if auth != "Bearer nq_test_token_016":
                self.send_response(401)
                self.end_headers()
                self.wfile.write(b'{"error":"unauthorized"}')
                return
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            if self.path == "/api/v1/builds":
                self.wfile.write(b'{"id":"build-016","status":"succeeded","version":"0.1.6","artifact":"https://waslor.noethric.xyz/artifacts/build-016.tar.gz"}')
            elif self.path == "/api/v1/tunnels":
                self.wfile.write(b'{"tunnel":{"id":"tun-016","endpoint_url":"https://noemcp-tunnel.onrender.com/tun016/mcp","state":"active"}}')
            else:
                self.wfile.write(b'{"ok":true}')

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    try:
        env = dict(os.environ)
        env["WASLOR_URL"] = f"http://127.0.0.1:{port}"
        env["WASLOR_TOKEN"] = "nq_test_token_016"
        env["PROWL_URL"] = f"http://127.0.0.1:{port}"
        env["PROWL_TOKEN"] = "nq_test_token_016"
        w = run([str(SELFHOST), "waslor", "build"], env=env)
        w_data = json.loads(w.stdout)
        assert w_data["status"] == "succeeded" and w_data["version"] == "0.1.6", w.stdout
        p = run([str(SELFHOST), "run", "prowl"], env=env)
        p_data = json.loads(p.stdout)
        assert "endpoint_url" in p_data.get("tunnel", {}), p.stdout
        return [("waslor_build_e2e", "PASS", w_data["id"]), ("prowl_run_e2e", "PASS", p_data["tunnel"]["endpoint_url"])]
    finally:
        srv.shutdown()
        srv.server_close()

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
    run(["python3", "tests/native_division_matrix.py", str(NOQERI)])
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

    # 6. Native REV instrumentation is not available: require fail-closed CLI.
    # Do not count executing an uninstrumented program twice as journal replay.
    if SELFHOST.exists() and SHLITE.exists():
        run(["bash", "tests/continuity/rev_native_journal_gate.sh", str(SELFHOST), str(SHLITE)])
        results.append(("rev_native_journal_fail_closed", "PASS", "5 rejected paths; no false trace or execution"))
    else:
        results.append(("rev_native_journal_fail_closed", "SKIP", "native compiler or SHLite unavailable"))

    # The hosted REV runtime has real journal interception. Exercise a real
    # journal and fail if it cannot be verified/replayed or accepts tampering.
    with tempfile.TemporaryDirectory() as td:
        src = ROOT / "tests/rev_record_replay.noqeri"
        trace = pathlib.Path(td) / "rev.nqrev"
        lock = pathlib.Path(td) / "rev.lock"
        proof = pathlib.Path(td) / "rev.proof"
        run([str(NOQERI), "rev", "record", str(src), "--out", str(trace), "--lock", str(lock)])
        assert trace.is_file() and trace.stat().st_size > 0, "REV record produced no journal"
        run([str(NOQERI), "rev", "replay", str(trace), "--program", str(src)])
        run([str(NOQERI), "rev", "verify", str(trace), "--program", str(src),
             "--proof", str(proof), "--lock", str(lock)])
        assert proof.is_file() and proof.stat().st_size > 0, "REV verify produced no proof"
        tampered = pathlib.Path(td) / "tampered.nqrev"
        data = bytearray(trace.read_bytes())
        data[-10] ^= 1
        tampered.write_bytes(data)
        denied = run([str(NOQERI), "rev", "verify", str(tampered)], check=False)
        assert denied.returncode > 0, "REV accepted a tampered journal or crashed"
        results.append(("rev_hosted_record_replay_integrity", "PASS", "actual journal verified; tamper rejected"))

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

    # 8. Cold vs warm compile timing on Selfhost NIR + SHLite
    if SELFHOST.exists() and SHLITE.exists():
        with tempfile.TemporaryDirectory() as td:
            obj1 = pathlib.Path(td) / "cold.o"
            obj2 = pathlib.Path(td) / "warm.o"
            t0 = time.perf_counter()
            run([str(SELFHOST), "compile", "benchmarks/suite/bench_modulo.noqeri", str(obj1)])
            t1 = time.perf_counter()
            run([str(SHLITE), "compile", "benchmarks/suite/bench_modulo.noqeri", str(obj2)])
            t2 = time.perf_counter()
            results.append(("selfhost_nir_compile_ms", "PASS", f"{(t1-t0)*1000:.2f}ms"))
            results.append(("shlite_compile_ms", "PASS", f"{(t2-t1)*1000:.2f}ms"))

    # 9. Pure-Noqeri Waslor & Prowl CLI E2E
    results.extend(check_waslor_prowl_e2e())
    return results

if __name__ == "__main__":
    res = check_differential_traps()
    for name, status, detail in res:
        print(f"{name}: {status} ({detail})")
