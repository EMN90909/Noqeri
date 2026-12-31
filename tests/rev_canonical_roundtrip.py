#!/usr/bin/env python3
"""Cross-check actual pure-Noqeri record/replay with independent SHA/HMAC."""
import hashlib
import hmac
import pathlib
import struct
import subprocess
import sys
import tempfile
root = pathlib.Path(__file__).resolve().parent
compiler = pathlib.Path(sys.argv[1]).resolve()
key = bytes(32)
id_bytes, payload = b"abc", b"xyz"
result = hashlib.sha256(payload).digest()
trace = b"NQREV3\x00\x01" + struct.pack("<I", 2)
chain = bytes(32)
for sensitivity in (0, 1):
    header = bytes([sensitivity]) + struct.pack("<II", len(id_bytes), len(payload))
    chain = hashlib.sha256(chain + header + result + hashlib.sha256(id_bytes).digest() + hashlib.sha256(payload).digest()).digest()
    trace += header + id_bytes + payload + result + chain
proof = hmac.new(key, chain + struct.pack("<Q", 2), hashlib.sha256).digest()
with tempfile.TemporaryDirectory() as td:
    exe = pathlib.Path(td) / "roundtrip"
    subprocess.run([str(compiler), "build-exe", "--unsafe", str(root / "rev_journal_roundtrip.noqeri"), str(exe)], check=True, timeout=90)
    r = subprocess.run([str(exe)], text=True, capture_output=True, check=True, timeout=30)
    values = [int(x) for x in r.stdout.splitlines()]
    assert values == list(trace + proof) + [0], (values, list(trace + proof) + [0])
    subprocess.run([str(compiler), "build-exe", "--unsafe", str(root / "rev_order_fingerprint.noqeri"), str(exe)], check=True, timeout=90)
    assert subprocess.check_output([str(exe)], text=True, timeout=10).strip() == "0"
    print("PASS: canonical two-event journal, exact independent SHA/HMAC, replay order, exhaustion, and optimizer mutation guard")
