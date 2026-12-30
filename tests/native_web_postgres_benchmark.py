#!/usr/bin/env python3
"""Live PostgreSQL-backed Noqeri native-web load test. No simulated database responses."""
import concurrent.futures
import http.client
import json
import os
from pathlib import Path
import re
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse

binary = str(Path(sys.argv[1]).resolve())
out = Path(sys.argv[2]).resolve()
out.mkdir(parents=True, exist_ok=True)
DATABASE_URL = os.environ["DATABASE_URL"]

def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]

def request(port, method="GET", body=None, cookie=None):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    headers = {"Accept": "text/html"}
    if body is not None:
        headers["Content-Type"] = "application/x-www-form-urlencoded"
    if cookie:
        headers["Cookie"] = cookie
    started = time.perf_counter_ns()
    try:
        c.request(method, "/", body=body, headers=headers)
        r = c.getresponse()
        data = r.read()
        return r.status, dict(r.getheaders()), data, (time.perf_counter_ns() - started) / 1e6
    finally:
        c.close()

def percentile(items, p):
    s = sorted(items)
    if not s:
        return None
    k = (len(s) - 1) * p / 100
    low = int(k)
    return round(s[low] + (s[min(low + 1, len(s) - 1)] - s[low]) * (k - low), 3)

def proc_rss_kib(pid):
    try:
        text = Path(f"/proc/{pid}/status").read_text()
        return int(re.search(r"^VmRSS:\s*(\d+) kB", text, re.M).group(1))
    except (FileNotFoundError, AttributeError, ProcessLookupError):
        return 0

def pg_scalar(sql):
    cp = subprocess.run(["psql", DATABASE_URL, "-X", "-A", "-t", "-c", sql],
                        check=True, capture_output=True, text=True)
    return cp.stdout.strip()

with tempfile.TemporaryDirectory(prefix="noqeri-pg-bench-") as tmp:
    root = Path(tmp)
    app = root / "app"
    app.mkdir()
    (app / "main.noqeri").write_text('''
database {
  engine: "postgresql"
  dsn_env: "DATABASE_URL"
}
query records = "SELECT id, name FROM bench_records ORDER BY id DESC LIMIT 20"
route "/" {
  main {
    h1 { "Noqeri PostgreSQL benchmark" }
    pre { records }
    form on.submit {
      db.execute("INSERT INTO bench_records(name) VALUES (:name)", name: form.name)
    } {
      input name: "name" type: "text" {}
      button type: "submit" { "Add record" }
    }
  }
}
''')
    pg_scalar("CREATE TABLE IF NOT EXISTS bench_records (id BIGSERIAL PRIMARY KEY, name TEXT NOT NULL); TRUNCATE bench_records RESTART IDENTITY; INSERT INTO bench_records(name) SELECT 'seed-' || i FROM generate_series(1,100) AS s(i);")
    assert int(pg_scalar("SELECT count(*) FROM bench_records")) == 100

    drivers = subprocess.check_output([binary, "drivers"], text=True, timeout=15)
    (out / "drivers.txt").write_text(drivers)
    assert "postgresql: compiled" in drivers, "Noqeri executable lacks compiled libpq driver:\n" + drivers
    port = free_port()
    env = dict(os.environ)
    proc = subprocess.Popen([binary, "serve-app", str(app), str(port), str(root / "state.nqkv")],
                            env=env, stdout=(out / "server.log").open("w"),
                            stderr=subprocess.STDOUT)
    peak_rss = [0]
    samples = []
    quit_monitor = threading.Event()
    def monitor():
        while not quit_monitor.is_set():
            mem = proc_rss_kib(proc.pid)
            peak_rss[0] = max(peak_rss[0], mem)
            samples.append(mem)
            quit_monitor.wait(0.02)
    thread = threading.Thread(target=monitor, daemon=True)
    thread.start()
    try:
        for _ in range(100):
            assert proc.poll() is None, "Server exited; inspect server.log"
            try:
                status, headers, html, _ = request(port)
                break
            except (OSError, TimeoutError):
                time.sleep(.1)
        else:
            raise AssertionError("Noqeri PostgreSQL HTTP server failed to listen")

        assert status == 200, (status, html[:500])
        assert b"seed-100" in html, "Real PostgreSQL seed data not visible in HTTP response"
        token = re.search(rb'name="_nq_csrf" value="([^"]+)"', html)
        action = re.search(rb'name="_nq_action" value="([^"]+)"', html)
        assert token and action, "Missing native Noqeri form tokens"
        cookie = headers.get("Set-Cookie", "").split(";")[0]
        assert cookie, "Missing session cookie"
        submission = urllib.parse.urlencode({
            "_nq_action": action.group(1).decode(),
            "_nq_csrf": token.group(1).decode(),
            "name": "postgres-live-write",
        })
        post_status, _, _, _ = request(port, "POST", submission, cookie)
        assert post_status == 303, post_status
        assert int(pg_scalar("SELECT count(*) FROM bench_records WHERE name='postgres-live-write'")) == 1
        assert int(pg_scalar("SELECT count(*) FROM bench_records")) == 101

        def bench(n, concurrency, label):
            def one(_):
                try:
                    st, _, body, ms = request(port)
                    return st, ms, (b"Noqeri PostgreSQL benchmark" in body and b"postgres-live-write" in body)
                except Exception:
                    return 0, 0, False
            t0 = time.perf_counter()
            with concurrent.futures.ThreadPoolExecutor(max_workers=concurrency) as pool:
                results = list(pool.map(one, range(n)))
            duration = time.perf_counter() - t0
            ok = [r[1] for r in results if r[0] == 200 and r[2]]
            failed = len(results) - len(ok)
            result = {
                "name": label, "requests": n, "concurrency": concurrency,
                "successful": len(ok), "failed": failed,
                "seconds": round(duration, 3),
                "rps": round(len(ok) / duration, 2) if duration else 0,
                "latency_ms": {
                    "p50": percentile(ok, 50), "p95": percentile(ok, 95),
                    "p99": percentile(ok, 99), "mean": round(statistics.mean(ok), 3) if ok else None,
                },
            }
            print(json.dumps(result), flush=True)
            assert failed == 0, f"HTTP/status/DB failure in {label}: {failed}/{n}"
            return result

        bench(50, 2, "warmup")
        tests = [bench(500, 1, "read_c1"), bench(1000, 8, "read_c8"),
                 bench(1000, 32, "read_c32")]
        summary = {
            "stack": "Noqeri native C++ bootstrap web runtime + libpq + live PostgreSQL",
            "compiler_sha": os.getenv("GITHUB_SHA", "unknown"),
            "runner": subprocess.check_output(["uname", "-a"], text=True).strip(),
            "rows_verified": int(pg_scalar("SELECT count(*) FROM bench_records")),
            "write_verified": True,
            "server_idle_rss_kib": samples[0] if samples else 0,
            "server_peak_rss_kib": peak_rss[0],
            "server_peak_rss_mib": round(peak_rss[0] / 1024, 3),
            "server_memory_scope": "Noqeri HTTP process only, excludes PostgreSQL and build process",
            "tests": tests,
        }
        (out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
        with (out / "summary.md").open("w") as f:
            f.write("# Noqeri + PostgreSQL API benchmark\n\n")
            f.write("Live PostgreSQL (not a mock); Noqeri native web/bootstrap C++ stack, **not** native NIR.\n\n")
            f.write(f"Peak Noqeri server RSS: **{summary['server_peak_rss_mib']} MiB** (PostgreSQL excluded).\n\n")
            f.write("| Test | Requests | Concurrency | RPS | p50 ms | p95 ms | p99 ms | Failures |\n|---|---:|---:|---:|---:|---:|---:|---:|\n")
            for t in tests:
                l = t["latency_ms"]
                f.write(f"| {t['name']} | {t['requests']} | {t['concurrency']} | {t['rps']} | {l['p50']} | {l['p95']} | {l['p99']} | {t['failed']} |\n")
            f.write("\nValues describe a loopback GitHub-hosted runner and are not production capacity claims.\n")
        print(json.dumps(summary, indent=2), flush=True)
    finally:
        quit_monitor.set()
        thread.join(timeout=2)
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
