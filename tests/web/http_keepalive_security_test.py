#!/usr/bin/env python3
import os
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def wait_port(port, timeout=5.0):
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                return True
        except OSError:
            time.sleep(0.05)
    return False


def recv_http_response(sock):
    buf = b""
    while b"\r\n\r\n" not in buf:
        chunk = sock.recv(4096)
        if not chunk:
            break
        buf += chunk
    if b"\r\n\r\n" not in buf:
        return None, b"", b""
    hdr_end = buf.index(b"\r\n\r\n")
    hdr_raw = buf[:hdr_end].decode("latin1")
    body = buf[hdr_end + 4 :]
    cl = 0
    for line in hdr_raw.split("\r\n")[1:]:
        if ":" in line:
            k, v = line.split(":", 1)
            if k.strip().lower() == "content-length":
                cl = int(v.strip())
    while len(body) < cl:
        chunk = sock.recv(4096)
        if not chunk:
            break
        body += chunk
    status = int(hdr_raw.split("\r\n")[0].split()[1])
    return status, hdr_raw, body[:cl]


def test_static_keepalive_and_security(web_bin):
    port = free_port()
    with tempfile.TemporaryDirectory() as td:
        with open(os.path.join(td, "index.html"), "w") as f:
            f.write("<!doctype html><h1>ok</h1>")
        proc = subprocess.Popen(
            [web_bin, "serve", td, str(port)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            assert wait_port(port), "static serve failed to listen"
            # 1. Persistent keep-alive reuse (5 requests on 1 socket)
            with socket.create_connection(("127.0.0.1", port), timeout=3.0) as s:
                for _ in range(5):
                    s.sendall(b"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n")
                    st, hdr, body = recv_http_response(s)
                    assert st == 200, f"expected 200, got {st}"
                    assert "connection: keep-alive" in hdr.lower(), f"missing keep-alive: {hdr}"
                    assert b"<h1>ok</h1>" in body

            # 2. Reject bare LF smuggling, CL+TE conflict, and path traversal
            for bad_req in [
                b"GET / HTTP/1.1\nHost: 127.0.0.1\r\n\r\n",
                b"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n",
                b"GET /../etc/passwd HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n",
            ]:
                with socket.create_connection(("127.0.0.1", port), timeout=2.0) as s:
                    s.sendall(bad_req)
                    st, _, _ = recv_http_response(s)
                    assert st == 400, f"expected 400 for {bad_req!r}, got {st}"
            print("PASS: Static serve HTTP/1.1 keep-alive & smuggling/traversal rejections")
        finally:
            proc.terminate()
            proc.wait(timeout=3)


def bench_keepalive(port, conns, reqs_per_conn):
    latencies = []
    errors = 0
    lock = threading.Lock()

    def worker():
        nonlocal errors
        local_lat = []
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=5.0) as s:
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                req = f"GET /healthz HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n\r\n".encode()
                for _ in range(reqs_per_conn):
                    t0 = time.perf_counter()
                    s.sendall(req)
                    st, _, _ = recv_http_response(s)
                    dt = (time.perf_counter() - t0) * 1000.0
                    if st != 200:
                        with lock:
                            errors += 1
                    else:
                        local_lat.append(dt)
        except OSError:
            with lock:
                errors += 1
        with lock:
            latencies.extend(local_lat)

    t0 = time.perf_counter()
    threads = [threading.Thread(target=worker) for _ in range(conns)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = time.perf_counter() - t0
    total = len(latencies)
    rps = total / elapsed if elapsed > 0 else 0.0
    latencies.sort()
    p50 = latencies[int(0.50 * (total - 1))] if total else 0.0
    p95 = latencies[int(0.95 * (total - 1))] if total else 0.0
    p99 = latencies[int(0.99 * (total - 1))] if total else 0.0
    return total, errors, rps, p50, p95, p99


def test_dynamic_serve_app(web_bin, root):
    port = free_port()
    with tempfile.TemporaryDirectory() as td:
        app_src = os.path.join(root, "examples", "native_web_motion", "main.noqeri")
        state_file = os.path.join(td, "state.json")
        proc = subprocess.Popen(
            [web_bin, "serve-app", app_src, str(port), state_file],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            if not wait_port(port, timeout=8.0):
                out, err = proc.communicate(timeout=1)
                raise AssertionError(f"serve-app failed to listen: out={out!r} err={err!r}")
            # Security checks on serve-app
            for bad_req in [
                b"GET /healthz HTTP/1.1\r\nHost: 127.0.0.1:" + str(port).encode() + b"\r\nTransfer-Encoding: chunked\r\n\r\n",
                b"GET /healthz HTTP/1.1\r\nHost: 127.0.0.1:" + str(port).encode() + b"\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n",
            ]:
                with socket.create_connection(("127.0.0.1", port), timeout=2.0) as s:
                    s.sendall(bad_req)
                    st, _, _ = recv_http_response(s)
                    assert st == 400, f"expected 400 on serve-app for {bad_req!r}, got {st}"

            # Keep-alive benchmarks: 1, 100, 500 concurrent connections
            for conns, reqs in [(1, 200), (100, 20), (500, 5)]:
                total, errs, rps, p50, p95, p99 = bench_keepalive(port, conns, reqs)
                print(
                    f"BENCH conns={conns} reqs={total} errors={errs} rps={rps:.1f} "
                    f"p50={p50:.2f}ms p95={p95:.2f}ms p99={p99:.2f}ms"
                )
                assert errs == 0, f"unexpected errors during {conns}-conn keep-alive bench: {errs}"
            rss_kb = 0
            try:
                with open(f"/proc/{proc.pid}/status") as sf:
                    for line in sf:
                        if line.startswith("VmRSS:"):
                            rss_kb = int(line.split()[1])
            except OSError:
                pass
            print(f"PASS: serve-app keep-alive benchmarks & framing security (VmRSS={rss_kb} kB)")
        finally:
            proc.terminate()
            proc.wait(timeout=3)


def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    web_bin = os.environ.get("NOQERI_WEB_BIN", os.path.join(root, "build", "noqeri-web"))
    if not os.path.exists(web_bin):
        print(f"ERROR: noqeri-web not found at {web_bin}", file=sys.stderr)
        return 1
    test_static_keepalive_and_security(web_bin)
    test_dynamic_serve_app(web_bin, root)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
