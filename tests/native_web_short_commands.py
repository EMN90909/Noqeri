#!/usr/bin/env python3
"""Verify the short native web commands and hosting environment defaults."""
import http.client
import pathlib
import socket
import subprocess
import sys
import tempfile
import time


web = pathlib.Path(sys.argv[1]).resolve()
root = pathlib.Path(__file__).resolve().parents[1]
static_source = root / "examples" / "native_web_static"
app_source = root / "examples" / "native_web_single_file.noqeri"


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


with tempfile.TemporaryDirectory() as folder:
    output = pathlib.Path(folder) / "dist"
    result = subprocess.run([str(web), "frontend", str(static_source), str(output)],
                            text=True, capture_output=True)
    assert result.returncode == 0, result.stderr
    assert (output / "index.html").is_file()
    assert (output / "theme.css").is_file()

    for alias in ("app", "backend"):
        port = free_port()
        env = {"NOQERI_WEB_HOST": "127.0.0.1", "PORT": str(port)}
        import os
        process_env = os.environ.copy()
        process_env.update(env)
        process = subprocess.Popen([str(web), alias, str(app_source)], env=process_env,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            response = None
            for _ in range(80):
                if process.poll() is not None:
                    raise AssertionError(alias + " failed: " + process.stderr.read())
                try:
                    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=1)
                    connection.request("GET", "/")
                    response = connection.getresponse()
                    body = response.read().decode()
                    connection.close()
                    break
                except OSError:
                    time.sleep(0.05)
            assert response is not None and response.status == 200
            assert "Hello from Noqeri" in body
        finally:
            process.terminate()
            try:
                process.communicate(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.communicate()

print("PASS: short frontend/app/backend commands and PORT/NOQERI_WEB_HOST")
