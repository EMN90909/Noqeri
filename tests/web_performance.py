#!/usr/bin/env python3
"""Linux loopback qualification for an already running native application."""
import http.client
import json
import math
import pathlib
import sys
import time

port, pid = map(int, sys.argv[1:3])
def request(path, method="GET", headers=None):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    started = time.perf_counter()
    try:
        conn.request(method, path, headers=headers or {})
        response = conn.getresponse()
        body = response.read()
        return (time.perf_counter()-started)*1000, response.status, dict((k.lower(),v) for k,v in response.getheaders()), body
    finally:
        conn.close()

for i in range(100):
    try:
        _, status, _, body = request("/health")
        assert status == 200 and json.loads(body)["status"] == "ok"
        break
    except OSError:
        time.sleep(.1)
else:
    raise AssertionError("server not ready")
for _ in range(30):
    request("/health")
times=[]
for _ in range(300):
    elapsed, status, _, body = request("/health")
    assert status == 200 and json.loads(body)["status"] == "ok"
    times.append(elapsed)
p95=sorted(times)[math.ceil(.95*len(times))-1]
_, status, headers, page = request("/")
assert status == 200 and "public" in headers["cache-control"] and "max-age=" in headers["cache-control"]
assert "set-cookie" not in headers and b"<script" not in page
_, status, headers, other = request("/about")
assert status == 200 and "public" in headers["cache-control"] and b"<script" not in other
_, status, _, head = request("/", "HEAD")
assert status == 200 and not head
_, status, _, _ = request("/missing")
assert status == 404
time.sleep(.3)
rss_kib=int(next(s for s in pathlib.Path(f"/proc/{pid}/status").read_text().splitlines() if s.startswith("VmRSS:")).split()[1])
print(json.dumps({"warm_api_p95_ms":p95,"idle_rss_mib":rss_kib/1024,"samples":len(times)},indent=2))
assert p95 < 10, f"warm API p95 {p95:.2f}ms"
assert rss_kib < 20*1024, f"idle RSS {rss_kib/1024:.2f} MiB"
