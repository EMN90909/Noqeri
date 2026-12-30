#!/usr/bin/env python3
"""Compile and execute NIR-generated C11 and LLVM IR on the actual host.
A target reported here must execute both binaries and match the oracle.
No target inherits another target's stdout.
"""
import argparse
import pathlib
import platform
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
TARGETS = {
    "linux-64": ("Linux", {"x86_64", "amd64"}, "x86_64-unknown-linux-gnu"),
    "linux-arm64": ("Linux", {"aarch64", "arm64"}, "aarch64-unknown-linux-gnu"),
    "windows-64": ("Windows", {"amd64", "x86_64"}, "x86_64-pc-windows-msvc"),
    "macos-64": ("Darwin", {"x86_64", "amd64"}, "x86_64-apple-darwin"),
    "macos-arm64": ("Darwin", {"arm64", "aarch64"}, "arm64-apple-darwin"),
}

p = argparse.ArgumentParser()
p.add_argument("--target", choices=TARGETS, required=True)
p.add_argument("--artifacts", type=pathlib.Path, required=True)
p.add_argument("--clang", default="clang")
args = p.parse_args()
os_name, machines, triple = TARGETS[args.target]
assert platform.system() == os_name and platform.machine().lower() in machines, (
    args.target, platform.system(), platform.machine()
)
src = args.artifacts / (args.target + ".c")
ir = args.artifacts / (args.target + ".ll")
assert f"noqeri-target: {args.target} triple={triple}" in src.read_text()
assert re.findall(r'^target triple = "([^"]+)"$', ir.read_text(), re.M) == [triple]
expected = ["42", "16"]
with tempfile.TemporaryDirectory() as d:
    temp = pathlib.Path(d)
    exe_ext = ".exe" if os_name == "Windows" else ""
    obj_ext = ".obj" if os_name == "Windows" else ".o"
    native_c = temp / ("nir-c" + exe_ext)
    native_llvm = temp / ("nir-llvm" + exe_ext)
    obj = temp / ("nir-llvm" + obj_ext)
    subprocess.run([args.clang, "-std=c11", "-O2", str(src), "-o", str(native_c)], check=True)
    subprocess.run([args.clang, "-target", triple, "-O2", "-c", str(ir), "-o", str(obj)], check=True)
    subprocess.run([args.clang, "-O2", str(obj), str(ROOT / "tests/nir_platform_runtime.c"), "-o", str(native_llvm)], check=True)
    for name, binary in (("C11", native_c), ("LLVM", native_llvm)):
        actual = subprocess.run([str(binary)], check=True, capture_output=True, text=True, timeout=15).stdout.splitlines()
        assert actual == expected, (args.target, name, actual)
        print(f"EXECUTED {args.target} {name}: {actual}")
