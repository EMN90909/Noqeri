#!/usr/bin/env python3
"""Verify lexical binding identity and explicit unsafe manifest permission."""
import argparse
import pathlib
import subprocess
import tempfile

def run(args, **kwargs):
    return subprocess.run([str(x) for x in args], capture_output=True, text=True, timeout=60, **kwargs)

p = argparse.ArgumentParser()
p.add_argument("--compiler", required=True)
p.add_argument("--lite")
args = p.parse_args()
compilers = [("NIR", pathlib.Path(args.compiler).resolve())]
if args.lite:
    compilers.append(("SH Lite", pathlib.Path(args.lite).resolve()))
sources = {
    "shadow": ("function f(): int { let x: int = 7 if true { let x: int = 42 print(x) } return x }\nprint(f())\n", "42\n7\n"),
    "collision": ("function f(): int { let fn_Iq5s3a2q12: int = 17 let fn_vswKhfB8yf: int = 42 print(fn_Iq5s3a2q12) return fn_vswKhfB8yf }\nprint(f())\n", "17\n42\n"),
    "parameter": ("function f(x: int): int { if true { let x: int = 99 print(x) } return x }\nprint(f(17))\n", "99\n17\n"),
    "mutation": ("function f(): int { let x: int = 7 if true { x = 8 } return x }\nprint(f())\n", "8\n"),
}
with tempfile.TemporaryDirectory() as td:
    root = pathlib.Path(td)
    for label, c in compilers:
        for name, (source, expected) in sources.items():
            src = root / (name + ".noqeri")
            src.write_text(source)
            exe = root / "app"
            exe.unlink(missing_ok=True)
            result = run([c, "build-exe", src, "-o", exe])
            assert result.returncode == 0 and exe.is_file(), (label, name, result.stderr)
            output = run([exe])
            assert output.returncode == 0 and output.stdout == expected, (label, name, output.stdout, output.stderr)
            print("PASS", label, name)
            if label == "NIR":
                emitted = root / "app.c"
                r = run([c, "emit-c", src, emitted])
                assert r.returncode == 0, (label, name, r.stderr)
                r = run(["cc", "-std=c11", "-O2", emitted, "-o", exe])
                assert r.returncode == 0, (label, name, r.stderr)
                output = run([exe])
                assert output.returncode == 0 and output.stdout == expected, ("C11", name, output.stdout)
                print("PASS C11", name)
        # A source-level function symbol collision must fail closed rather than
        # bind the second declaration/call to the first function.
        colliding_funcs = root / "function-collision.noqeri"
        colliding_funcs.write_text("function fn_Iq5s3a2q12(): int { return 17 }\nfunction fn_vswKhfB8yf(): int { return 42 }\nprint(fn_Iq5s3a2q12())\nprint(fn_vswKhfB8yf())\n")
        exe.unlink(missing_ok=True)
        rejected = run([c, "build-exe", colliding_funcs, "-o", exe])
        assert rejected.returncode != 0 and "-212" in rejected.stderr and not exe.exists(), (label, rejected)
        print("PASS", label, "function symbol collision rejected")
        manifest = root / "manifest.txt"
        src = root / "unsafe.noqeri"
        src.write_text("function f(p: *int): int { return p[0] }\nexport function main(): int { return 0 }\n")
        manifest.write_text(src.name + "\n")
        direct = run([c, "check", src])
        assert direct.returncode != 0 and "-209" in direct.stderr, (label, direct.stderr)
        for mode in ("compile-manifest", "compile-manifest-exe"):
            out = root / "out"
            out.unlink(missing_ok=True)
            denied = run([c, mode, root, manifest, out])
            assert denied.returncode != 0 and "-209" in denied.stderr and not out.exists(), (label, mode, denied.stderr)
            allowed = run([c, mode, "--unsafe", "--unsafe", root, manifest, out])
            assert allowed.returncode == 0 and out.is_file(), (label, mode, allowed.stderr)
            print("PASS", label, mode, "denied by default; explicit unsafe allowed")
