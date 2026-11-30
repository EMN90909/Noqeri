#!/usr/bin/env python3
"""Build and exercise the portable-C HTTP and WebSocket native ABI."""
import pathlib
import socket
import struct
import subprocess
import sys
import tempfile
import time


ROOT = pathlib.Path(__file__).resolve().parent.parent
NOQERI = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "noqeri")


def connect_retry(port, process):
    deadline = time.time() + 8
    while time.time() < deadline:
        if process.poll() is not None:
            raise AssertionError(f"native server exited early with status {process.returncode}")
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=5)
        except OSError:
            time.sleep(0.05)
    raise AssertionError(f"native server did not listen on port {port}")


def run_fixture(source_name, port):
    source = ROOT / "tests" / source_name
    with tempfile.TemporaryDirectory(prefix="noqeri-portable-web-") as temp:
        output = pathlib.Path(temp) / source.stem
        subprocess.run(
            [str(NOQERI), "check", str(source)], check=True, cwd=ROOT,
            stdout=subprocess.DEVNULL,
        )
        subprocess.run(
            [str(NOQERI), "build-exe", str(source), str(output), "--backend=c", "-O0"],
            check=True, cwd=ROOT, stdout=subprocess.DEVNULL,
        )
        process = subprocess.Popen(
            [str(output)], cwd=ROOT, stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
        )
        try:
            return process, output
        except Exception:
            process.kill()
            process.wait()
            detail = process.stderr.read().decode(errors="replace")
            raise AssertionError(f"{source_name} failed to start: {detail}")


def read_until(sock, marker):
    data = b""
    while marker not in data:
        chunk = sock.recv(4096)
        if not chunk:
            raise AssertionError("connection closed before WebSocket handshake")
        data += chunk
        if len(data) > 8192:
            raise AssertionError("WebSocket handshake exceeded bound")
    return data


def read_exact(sock, length):
    data = b""
    while len(data) < length:
        chunk = sock.recv(length - len(data))
        if not chunk:
            raise AssertionError("connection closed in WebSocket frame")
        data += chunk
    return data


def websocket_test():
    process, _ = run_fixture("portable_websocket_abi.noqeri", 18081)
    try:
        with connect_retry(18081, process) as sock:
            sock.sendall(
                b"GET /ws HTTP/1.1\r\n"
                b"Host: 127.0.0.1:18081\r\n"
                b"Upgrade: websocket\r\n"
                b"Connection: Upgrade\r\n"
                b"Sec-WebSocket-Version: 13\r\n"
                b"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n"
            )
            handshake = read_until(sock, b"\r\n\r\n")
            if not handshake.startswith(b"HTTP/1.1 101 "):
                raise AssertionError(f"unexpected WebSocket handshake: {handshake!r}")

            payload = b"portable-client-message"
            mask = b"\x01\x02\x03\x04"
            masked = bytes(value ^ mask[index % 4] for index, value in enumerate(payload))
            sock.sendall(bytes([0x81, 0x80 | len(payload)]) + mask + masked)

            first, second = read_exact(sock, 2)
            length = second & 0x7F
            if first != 0x81 or second & 0x80:
                raise AssertionError("native WebSocket response was not an unmasked text frame")
            if length == 126:
                length = struct.unpack(">H", read_exact(sock, 2))[0]
            elif length == 127:
                length = struct.unpack(">Q", read_exact(sock, 8))[0]
            body = read_exact(sock, length)
            if body != b"noqeri-websocket-abi-ok":
                raise AssertionError(f"unexpected WebSocket response: {body!r}")
    finally:
        process.wait(timeout=5)
        if process.returncode != 0:
            raise AssertionError(f"WebSocket fixture exited with {process.returncode}")


def http_test():
    process, _ = run_fixture("portable_http_abi.noqeri", 18080)
    try:
        with connect_retry(18080, process) as sock:
            sock.sendall(b"GET /health HTTP/1.1\r\nHost: 127.0.0.1:18080\r\nConnection: close\r\n\r\n")
            response = b""
            while True:
                chunk = sock.recv(4096)
                if not chunk:
                    break
                response += chunk
        if not response.startswith(b"HTTP/1.1 200 OK\r\n"):
            raise AssertionError(f"unexpected HTTP response: {response!r}")
        if not response.endswith(b"\r\n\r\nnoqeri-http-abi-ok"):
            raise AssertionError(f"unexpected HTTP body: {response!r}")
    finally:
        process.wait(timeout=5)
        if process.returncode != 0:
            raise AssertionError(f"HTTP fixture exited with {process.returncode}")


http_test()
websocket_test()
print("portable HTTP/WebSocket ABI passed")
