#!/usr/bin/env python3
import os
import shutil
import subprocess
import sys
import tempfile
import time


def run_timed(cmd, cwd):
    t0 = time.perf_counter()
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    dt_ms = (time.perf_counter() - t0) * 1000.0
    return p.returncode, dt_ms, p.stdout, p.stderr


def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    sira = os.environ.get("SIRA_BIN", os.path.join(root, "build-selfhost-native", "sira"))
    if not os.path.exists(sira):
        print(f"ERROR: sira binary not found at {sira}", file=sys.stderr)
        return 1

    results = []
    with tempfile.TemporaryDirectory() as td:
        # 1. Sira (Noqeri)
        sdir = os.path.join(td, "sira_app")
        subprocess.run([sira, "new", "sira_app"], cwd=td, check=True, stdout=subprocess.DEVNULL)
        rc, cold_ms, _, _ = run_timed([sira, "build"], sdir)
        _, warm_ms, _, _ = run_timed([sira, "build"], sdir)
        if rc == 0:
            results.append(("sira (noqeri)", cold_ms, warm_ms))

        # 2. CMake + Ninja / Make (C)
        if shutil.which("cmake") and shutil.which("gcc"):
            cdir = os.path.join(td, "c_app")
            os.makedirs(cdir)
            with open(os.path.join(cdir, "main.c"), "w") as f:
                f.write("#include <stdio.h>\nint main(void){printf(\"42\\n\");return 0;}\n")
            with open(os.path.join(cdir, "CMakeLists.txt"), "w") as f:
                f.write("cmake_minimum_required(VERSION 3.16)\nproject(c_app C)\nadd_executable(c_app main.c)\n")
            if shutil.which("ninja"):
                bdir = os.path.join(cdir, "build_ninja")
                rc1, c1, _, _ = run_timed(["cmake", "-G", "Ninja", "-S", ".", "-B", bdir], cdir)
                rc2, c2, _, _ = run_timed(["cmake", "--build", bdir], cdir)
                _, w2, _, _ = run_timed(["cmake", "--build", bdir], cdir)
                if rc1 == 0 and rc2 == 0:
                    results.append(("cmake+ninja (C)", c1 + c2, w2))
            if shutil.which("make"):
                bdir = os.path.join(cdir, "build_make")
                rc1, c1, _, _ = run_timed(["cmake", "-S", ".", "-B", bdir], cdir)
                rc2, c2, _, _ = run_timed(["cmake", "--build", bdir], cdir)
                _, w2, _, _ = run_timed(["cmake", "--build", bdir], cdir)
                if rc1 == 0 and rc2 == 0:
                    results.append(("cmake+make (C)", c1 + c2, w2))

        # 3. Cargo (Rust)
        if shutil.which("cargo"):
            rdir = os.path.join(td, "rust_app")
            subprocess.run(["cargo", "new", "--bin", "--offline", "rust_app"], cwd=td, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if os.path.isdir(rdir):
                rc, c_ms, _, _ = run_timed(["cargo", "build", "--offline"], rdir)
                _, w_ms, _, _ = run_timed(["cargo", "build", "--offline"], rdir)
                if rc == 0:
                    results.append(("cargo (rust)", c_ms, w_ms))

        # 4. Go
        if shutil.which("go"):
            gdir = os.path.join(td, "go_app")
            os.makedirs(gdir)
            with open(os.path.join(gdir, "go.mod"), "w") as f:
                f.write("module example.com/go_app\ngo 1.21\n")
            with open(os.path.join(gdir, "main.go"), "w") as f:
                f.write("package main\nimport \"fmt\"\nfunc main(){fmt.Println(42)}\n")
            rc, c_ms, _, _ = run_timed(["go", "build", "-o", "go_app", "."], gdir)
            _, w_ms, _, _ = run_timed(["go", "build", "-o", "go_app", "."], gdir)
            if rc == 0:
                results.append(("go build", c_ms, w_ms))

        # 5. Bun / Node
        for tool in ("bun", "node"):
            if shutil.which(tool):
                jdir = os.path.join(td, f"{tool}_app")
                os.makedirs(jdir)
                with open(os.path.join(jdir, "app.js"), "w") as f:
                    f.write("console.log(42);\n")
                rc, c_ms, _, _ = run_timed([tool, "app.js"], jdir)
                if rc == 0:
                    results.append((tool, c_ms, c_ms))

    print(f"{'Tool':<20} {'Cold (ms)':>12} {'Warm (ms)':>12}")
    print("-" * 46)
    for name, cold, warm in results:
        print(f"{name:<20} {cold:>12.2f} {warm:>12.2f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
