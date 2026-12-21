#!/usr/bin/env python3
import json
import os
import re
import resource
import signal
import socket
import subprocess
import sys
import threading
import time
import urllib.request

ROOT = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(ROOT, "../.."))
NOQERI_WEB = os.path.join(REPO, "build/noqeri-web")
NOQERI_BIN = os.path.join(REPO, "build/noqeri")

STACKS = {
    "Noqeri": ([os.path.join(ROOT, "nq/server"), "{p}"], ROOT, {}),
    "Rust": ([os.path.join(ROOT, "rust/server"), "{p}"], ROOT, {}),
    "JS": (["node", "js/server.js", "{p}"], ROOT, {}),
    "TS": (["node", "--experimental-strip-types", "--no-warnings", "ts/server.ts", "{p}"], ROOT, {}),
    "HTMX": (["node", "htmx/server.js", "{p}"], ROOT, {}),
    "Ruby": (["ruby", "ruby/server.rb", "{p}"], ROOT, {}),
    "PHP": (["php", "-S", "127.0.0.1:{p}", "php/index.php"], ROOT, {}),
    "Astro": (["node", "astro/dist/server/entry.mjs"], ROOT, {"HOST": "127.0.0.1", "PORT": "{p}"}),
}


def tree_rss_mb(pid):
    tot = 0
    pids = [pid]
    out = subprocess.run(["pgrep", "-P", str(pid)], capture_output=True, text=True).stdout.split()
    pids += [int(x) for x in out if x.isdigit()]
    for q in pids:
        try:
            with open(f"/proc/{q}/status") as f:
                for line in f:
                    if line.startswith("VmRSS"):
                        tot += int(line.split()[1])
        except Exception:
            pass
    return tot / 1024.0


def raw_http(port, req):
    s = socket.create_connection(("127.0.0.1", port), timeout=5)
    s.sendall(req)
    d = b""
    try:
        while len(d) < 65536:
            c = s.recv(4096)
            if not c:
                break
            d += c
    except Exception:
        pass
    s.close()
    return d.decode("latin1")


def run_security(port):
    r = {}
    d = raw_http(port, b"GET /echo/%3Cscript%3Ealert(1)%3C/script%3E HTTP/1.0\r\n\r\n")
    r["xss_escaped"] = "<script>alert" not in d

    d = raw_http(port, b"GET /hello HTTP/1.0\r\n\r\n").lower()
    hdrs = [
        "x-content-type-options" in d,
        ("x-frame-options" in d or "frame-ancestors" in d),
        "content-security-policy" in d,
        "referrer-policy" in d,
    ]
    r["headers_4"] = sum(hdrs) == 4

    ok = True
    for pth in [
        "/static/..%2f..%2f..%2f..%2fetc/passwd",
        "/static/../../../../etc/passwd",
        "/..%2f..%2fetc/passwd",
        "/static/%2e%2e/%2e%2e/%2e%2e/etc/passwd",
    ]:
        d = raw_http(port, f"GET {pth} HTTP/1.0\r\n\r\n".encode())
        if "root:x" in d:
            ok = False
    r["traversal_blocked"] = ok

    d = raw_http(
        port,
        b"POST /write HTTP/1.0\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: 3\r\n\r\nv=x",
    )
    r["csrf_enforced"] = not d.startswith("HTTP/1.1 200") and not d.startswith("HTTP/1.0 200")

    big = b"v=" + b"A" * (10 * 1024 * 1024)
    try:
        s = socket.create_connection(("127.0.0.1", port), timeout=8)
        s.sendall(
            f"POST /write HTTP/1.0\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: {len(big)}\r\n\r\n".encode()
        )
        try:
            s.sendall(big)
        except Exception:
            pass
        d_b = b""
        try:
            d_b = s.recv(200)
        except Exception:
            pass
        s.close()
        r["bodylimit_10MB"] = not d_b.startswith(b"HTTP/1.1 200") and not d_b.startswith(b"HTTP/1.0 200")
    except Exception:
        r["bodylimit_10MB"] = True

    d = raw_http(port, b"GET /hello HTTP/1.1\r\nHost: x\r\nX: " + b"a" * 70000 + b"\r\n\r\n")
    r["hugeheader_rejected"] = not d.startswith("HTTP/1.1 200")
    r["score"] = sum(1 for k in ["xss_escaped", "headers_4", "traversal_blocked", "csrf_enforced", "bodylimit_10MB", "hugeheader_rejected"] if r[k])
    return r


def close_bench(port, threads=8, secs=5):
    res = []
    lat = []
    stop = time.time() + secs
    lk = threading.Lock()
    req_bytes = f"GET /hello HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nConnection: close\r\n\r\n".encode()

    def worker():
        n = ok = 0
        local_lat = []
        while time.time() < stop:
            t = time.time()
            try:
                s = socket.create_connection(("127.0.0.1", port), timeout=3)
                s.sendall(req_bytes)
                d = b""
                while True:
                    c = s.recv(65536)
                    if not c:
                        break
                    d += c
                    if b"\r\n\r\n" in d:
                        h, _, b = d.partition(b"\r\n\r\n")
                        m = re.search(rb"(?i)content-length:\s*(\d+)", h)
                        if m and len(b) >= int(m.group(1)):
                            break
                s.close()
                if d.startswith(b"HTTP/1.1 200") or d.startswith(b"HTTP/1.0 200"):
                    ok += 1
                    local_lat.append(time.time() - t)
            except Exception:
                pass
            n += 1
        with lk:
            res.append((n, ok))
            lat.extend(local_lat)

    th = [threading.Thread(target=worker) for _ in range(threads)]
    for t in th:
        t.start()
    for t in th:
        t.join()
    ok = sum(r[1] for r in res)
    lat.sort()
    return {
        "ok_rps": round(ok / secs),
        "p50_ms": round(lat[len(lat) // 2] * 1000, 2) if lat else None,
        "p99_ms": round(lat[int(len(lat) * 0.99)] * 1000, 2) if lat else None,
    }


def wr_req(p, m, path, body=b"", cookie=""):
    s = socket.create_connection(("127.0.0.1", p), timeout=3)
    h = (
        f"{m} {path} HTTP/1.1\r\nHost: 127.0.0.1:{p}\r\nConnection: close\r\n"
        f"Content-Type: application/x-www-form-urlencoded\r\nContent-Length: {len(body)}\r\n"
        + (f"Cookie: {cookie}\r\n" if cookie else "")
        + "\r\n"
    )
    s.sendall(h.encode() + body)
    d = b""
    while True:
        c = s.recv(65536)
        if not c:
            break
        d += c
        if b"\r\n\r\n" in d:
            hh, _, b = d.partition(b"\r\n\r\n")
            mm = re.search(rb"(?i)content-length:\s*(\d+)", hh)
            if mm and len(b) >= int(mm.group(1)):
                break
    s.close()
    return d.decode("latin1")


def wr_bench(p, name, threads=4, secs=4):
    def run_fn(fn_factory):
        ok = [0]
        stop = time.time() + secs
        lk = threading.Lock()

        def w():
            fn = fn_factory()
            while time.time() < stop:
                try:
                    d = fn()
                    if d.split(" ")[1][0] in "23":
                        with lk:
                            ok[0] += 1
                except Exception:
                    pass

        th = [threading.Thread(target=w) for _ in range(threads)]
        for t in th:
            t.start()
        for t in th:
            t.join()
        return round(ok[0] / secs)

    def write_worker_factory():
        if name != "Noqeri":
            return lambda: wr_req(p, "POST", "/write", b"v=bench")
        state = {"ck": ""}
        def step():
            d = wr_req(p, "GET", "/write", cookie=state["ck"])
            if not state["ck"]:
                m_ck = re.search(r"_nq_sid=\w+", d)
                if m_ck:
                    state["ck"] = m_ck.group(0)
            tok = re.search(r'_nq_csrf" value="(\w+)"', d).group(1)
            act = re.search(r'_nq_action" value="(\d+)"', d).group(1)
            return wr_req(p, "POST", "/write", f"_nq_action={act}&_nq_csrf={tok}&v=bench".encode(), state["ck"])
        return step

    return run_fn(write_worker_factory), run_fn(lambda: (lambda: wr_req(p, "GET", "/read")))


def ac(url, secs=8, c=64):
    o = subprocess.run(["autocannon", "-j", "-d", str(secs), "-c", str(c), url], capture_output=True, text=True).stdout
    return json.loads(o)


def micro(cmd):
    ts = []
    for _ in range(3):
        t = time.time()
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode != 0:
            raise RuntimeError(f"microbenchmark failed: {cmd}\n{p.stderr}")
        ts.append(time.time() - t)
    ts.sort()
    return round(ts[1], 3)


def main():
    results = {}
    port = 4100
    for name, (cmd_tpl, cwd, env_tpl) in STACKS.items():
        port += 1
        p = port
        cmd = [x.format(p=p) for x in cmd_tpl]
        env = dict(os.environ)
        env.update({k: v.format(p=p) for k, v in env_tpl.items()})
        env["NOQERI_WEB_HOST"] = "127.0.0.1"

        t0 = time.time()
        pr = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        boot = None
        while time.time() - t0 < 30:
            try:
                if urllib.request.urlopen(f"http://127.0.0.1:{p}/hello", timeout=1).status == 200:
                    boot = time.time() - t0
                    break
            except Exception:
                time.sleep(0.001)
        time.sleep(0.5)
        idle_rss = round(tree_rss_mb(pr.pid), 1)

        cb = close_bench(p)
        ka = ac(f"http://127.0.0.1:{p}/hello", 6, 64)
        ka_rps = round(ka["requests"]["average"]) if ka.get("2xx", 0) > 0 else 0
        ka_non2xx = ka.get("non2xx", 0) + ka.get("errors", 0)

        w_rps, r_rps = wr_bench(p, name)
        sec = run_security(p)
        peak_rss = round(tree_rss_mb(pr.pid), 1)

        pr.send_signal(signal.SIGTERM)
        try:
            pr.wait(5)
        except Exception:
            pr.kill()

        results[name] = {
            "boot_ms": round(boot * 1000) if boot else None,
            "idle_rss_mb": idle_rss,
            "peak_rss_mb": peak_rss,
            "close_rps": cb["ok_rps"],
            "p50_ms": cb["p50_ms"],
            "p99_ms": cb["p99_ms"],
            "ka_rps": ka_rps,
            "ka_non2xx": ka_non2xx,
            "write_rps": w_rps,
            "read_rps": r_rps,
            "sec_score": sec["score"],
            "sec": sec,
        }
        print(f"DONE {name}: {results[name]}", flush=True)

    rw_cmds = {
        "Noqeri": ([NOQERI_BIN, "run", os.path.join(ROOT, "rw/rw.noqeri")], [os.path.join(ROOT, "rw/cpu_nq")]),
        "Rust": ([os.path.join(ROOT, "rw/rw_rs")], [os.path.join(ROOT, "rw/cpu_rs")]),
        "JS": (["node", os.path.join(ROOT, "rw/rw.js")], ["node", os.path.join(ROOT, "rw/cpu.js")]),
        "TS": (["node", "--experimental-strip-types", "--no-warnings", os.path.join(ROOT, "rw/rw.js")], ["node", "--experimental-strip-types", "--no-warnings", os.path.join(ROOT, "rw/cpu.js")]),
        "Ruby": (["ruby", os.path.join(ROOT, "rw/rw.rb")], ["ruby", os.path.join(ROOT, "rw/cpu.rb")]),
        "PHP": (["php", os.path.join(ROOT, "rw/rw.php")], ["php", os.path.join(ROOT, "rw/cpu.php")]),
    }
    for name, (rw_c, cpu_c) in rw_cmds.items():
        results[name]["file_rw_s"] = micro(rw_c)
        results[name]["cpu_s"] = micro(cpu_c)
        print(f"MICRO {name}: rw={results[name]['file_rw_s']}s cpu={results[name]['cpu_s']}s", flush=True)

    with open(os.path.join(ROOT, "results.json"), "w") as f:
        json.dump(results, f, indent=2)

    lines = [
        "## Web & Native Benchmark Results (GitHub Actions `ubuntu-latest`)",
        "",
        "| Stack | Boot (ms) | Idle RAM (MB) | Peak RAM (MB) | Conn-Close req/s | p50 (ms) | p99 (ms) | Keep-Alive req/s | HTTP Write req/s | HTTP Read req/s | 100MB File R/W (s) | 50M CPU Loop (s) | Security (/6) |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for name, d in results.items():
        rw_s = d.get("file_rw_s", "n/a")
        cpu_s = d.get("cpu_s", "n/a")
        ka_str = f"{d['ka_rps']}" if d["ka_non2xx"] == 0 else f"{d['ka_rps']} ({d['ka_non2xx']} err)"
        lines.append(
            f"| **{name}** | {d['boot_ms']} | {d['idle_rss_mb']} | {d['peak_rss_mb']} | {d['close_rps']} | {d['p50_ms']} | {d['p99_ms']} | {ka_str} | {d['write_rps']} | {d['read_rps']} | {rw_s} | {cpu_s} | {d['sec_score']}/6 |"
        )

    md = "\n".join(lines) + "\n"
    print("\n" + md)
    summary_path = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary_path:
        with open(summary_path, "a") as f:
            f.write(md)


if __name__ == "__main__":
    main()
