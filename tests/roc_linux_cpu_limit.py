#!/usr/bin/env python3
"""Exercise emitted Linux x64 process CPU ceilings against the actual kernel."""
import pathlib
import resource
import signal
import subprocess
import sys
import tempfile
import time

compiler = pathlib.Path(sys.argv[1]).resolve()
lite = "--lite" in sys.argv[2:]

with tempfile.TemporaryDirectory() as td:
    root = pathlib.Path(td)
    src, exe, obj = (root / n for n in ("case.noqeri", "case", "case.o"))

    def write(fields, body="function main(): int { return 42 }"):
        src.write_text("// @roc(caps=none; " + fields + ")\n" + body + "\n")

    def build():
        exe.unlink(missing_ok=True)
        subprocess.run([str(compiler), "build-exe", str(src), "-o", str(exe)],
                       check=True, timeout=60)

    write("cpu_seconds=2")
    subprocess.run([str(compiler), "check", str(src)], check=True, timeout=30)
    for cmd in (("compile",) if lite else ("compile", "compile-arm64", "compile-llvm", "emit-c")):
        obj.unlink(missing_ok=True)
        r = subprocess.run([str(compiler), cmd, str(src), str(obj)], capture_output=True,
                           timeout=60)
        assert r.returncode != 0 and not obj.exists(), (cmd, r)
    build()
    assert subprocess.run([str(exe)], timeout=5).returncode == 42

    for fields in ("cpu_seconds=0", "cpu_seconds=-1", "cpu_seconds=2147483648",
                   "cpu_seconds=9223372036854775808", "cpu_seconds=1s",
                   "cpu_seconds=1; cpu_seconds=2", "cpu_seconds=1; tasks=1",
                   "cpu_seconds=1;", "cpu_secondss=1", "cpu_seconds=1; memory_bytes=4095"):
        write(fields)
        exe.unlink(missing_ok=True)
        r = subprocess.run([str(compiler), "build-exe", str(src), "-o", str(exe)],
                           capture_output=True, timeout=60)
        assert r.returncode != 0 and not exe.exists(), (fields, r)

    # Both field orders install independent, non-increasing process limits.
    spin = "function main(): int { while true { } return 0 }"
    for fields, inherit, expected in [
        ("cpu_seconds=1; memory_bytes=67108864", None, 1),
        ("memory_bytes=67108864; cpu_seconds=3", 1, 1),
    ]:
        write(fields, spin)
        build()
        def lower():
            if inherit is not None:
                resource.setrlimit(resource.RLIMIT_CPU, (inherit, inherit + 1))
        child = subprocess.Popen([str(exe)], preexec_fn=lower)
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                assert child.poll() is None, child.returncode
                limits = (pathlib.Path("/proc") / str(child.pid) / "limits").read_text()
                cpu = next(x for x in limits.splitlines() if x.startswith("Max cpu time"))
                mem = next(x for x in limits.splitlines() if x.startswith("Max address space"))
                if cpu.split()[3:5] == [str(expected)] * 2 and mem.split()[3:5] == ["67108864"] * 2:
                    break
                time.sleep(.005)
            else:
                raise AssertionError((cpu, mem))
            assert child.wait(timeout=15) == -signal.SIGKILL, child.returncode
            print("PASS actual process CPU hard ceiling and SIGKILL", fields)
        finally:
            if child.poll() is None:
                child.kill()
                child.wait()

    # An inherited zero ceiling must never be raised; Linux may kill the
    # process before the prelude even runs.
    write("cpu_seconds=3")
    build()
    def zero():
        resource.setrlimit(resource.RLIMIT_CPU, (0, 0))
    r = subprocess.run([str(exe)], preexec_fn=zero, timeout=5)
    assert r.returncode in (104, -signal.SIGKILL), r.returncode
    print("PASS zero inherited limit never executes user body")
