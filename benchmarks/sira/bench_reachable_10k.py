#!/usr/bin/env python3
"""
Honest 10,000+ reachable-line stress & compile-speed benchmark comparing
Noqeri (selfhost NIR + Sira) against C (gcc), C++ (g++), Rust (rustc), and Go (go build).
Every generated function is reachable and summed into main's checksum.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time


def run_measured(cmd, cwd):
    t0 = time.perf_counter()
    p = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    pid, status, rusage = os.wait4(p.pid, 0)
    dt_ms = (time.perf_counter() - t0) * 1000.0
    rc = os.waitstatus_to_exitcode(status)
    rss_mb = rusage.ru_maxrss / 1024.0
    out = p.stdout.read().decode("utf-8", errors="replace")
    err = p.stderr.read().decode("utf-8", errors="replace")
    p.stdout.close()
    p.stderr.close()
    return rc, dt_ms, rss_mb, out, err


def gen_noqeri_10k(path, lines_target=10_000):
    # Each function is 5 lines -> 2000 functions = 10,000+ reachable lines
    n_fns = max(100, lines_target // 5)
    parts = []
    for i in range(n_fns):
        parts.append(
            f"function nq_fn_{i}(x: int): int {{\n"
            f"    let a: int = x + {(i % 97) + 1}\n"
            f"    let b: int = a * 3 - {(i % 13) + 1}\n"
            f"    return b\n"
            f"}}\n"
        )
    group_size = 20
    n_groups = (n_fns + group_size - 1) // group_size
    for g in range(n_groups):
        start = g * group_size
        end = min(n_fns, start + group_size)
        parts.append(f"function nq_grp_{g}(): int {{\n    let s: int = 0\n")
        for i in range(start, end):
            parts.append(f"    s = s + nq_fn_{i}({i % 17})\n")
        parts.append("    return s\n}\n")
    n_super = (n_groups + group_size - 1) // group_size
    for sg in range(n_super):
        start = sg * group_size
        end = min(n_groups, start + group_size)
        parts.append(f"function nq_super_{sg}(): int {{\n    let s: int = 0\n")
        for g in range(start, end):
            parts.append(f"    s = s + nq_grp_{g}()\n")
        parts.append("    return s\n}\n")
    parts.append("function compute_all(): int {\n    let s: int = 0\n")
    for sg in range(n_super):
        parts.append(f"    s = s + nq_super_{sg}()\n")
    parts.append("    let rem: int = s % 1000000\n    return rem\n}\nprint(compute_all())\n")
    src = "".join(parts)
    with open(path, "w") as f:
        f.write(src)
    return src.count("\n"), n_fns


def gen_c_10k(path, n_fns):
    parts = ["#include <stdio.h>\n#include <stdint.h>\n"]
    for i in range(n_fns):
        parts.append(
            f"static int64_t c_fn_{i}(int64_t x) {{\n"
            f"    int64_t a = x + {(i % 97) + 1};\n"
            f"    int64_t b = a * 3 - {(i % 13) + 1};\n"
            f"    return b;\n"
            f"}}\n"
        )
    parts.append("int main(void) {\n    int64_t s = 0;\n")
    for i in range(n_fns):
        parts.append(f"    s += c_fn_{i}({i % 17});\n")
    parts.append('    printf("%lld\\n", (long long)(s % 1000000));\n    return 0;\n}\n')
    src = "".join(parts)
    with open(path, "w") as f:
        f.write(src)
    return src.count("\n")


def gen_rust_10k(path, n_fns):
    parts = []
    for i in range(n_fns):
        parts.append(
            f"#[inline(never)]\nfn rs_fn_{i}(x: i64) -> i64 {{\n"
            f"    let a = x + {(i % 97) + 1};\n"
            f"    let b = a * 3 - {(i % 13) + 1};\n"
            f"    b\n"
            f"}}\n"
        )
    parts.append("fn main() {\n    let mut s: i64 = 0;\n")
    for i in range(n_fns):
        parts.append(f"    s += rs_fn_{i}({i % 17});\n")
    parts.append('    println!("{}", s % 1000000);\n}\n')
    src = "".join(parts)
    with open(path, "w") as f:
        f.write(src)
    return src.count("\n")


def gen_go_10k(dir_path, n_fns):
    with open(os.path.join(dir_path, "go.mod"), "w") as f:
        f.write("module bench10k\ngo 1.21\n")
    parts = ['package main\nimport "fmt"\n']
    for i in range(n_fns):
        parts.append(
            f"func go_fn_{i}(x int64) int64 {{\n"
            f"    a := x + {(i % 97) + 1}\n"
            f"    b := a*3 - {(i % 13) + 1}\n"
            f"    return b\n"
            f"}}\n"
        )
    parts.append("func main() {\n    var s int64 = 0\n")
    for i in range(n_fns):
        parts.append(f"    s += go_fn_{i}({i % 17})\n")
    parts.append("    fmt.Println(s % 1000000)\n}\n")
    src = "".join(parts)
    with open(os.path.join(dir_path, "main.go"), "w") as f:
        f.write(src)
    return src.count("\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--lines", type=int, default=10_000)
    args = parser.parse_args()

    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    noqeri = os.environ.get("NOQERI_BIN", os.path.join(root, "build-selfhost-native", "noqeri-stage4-native"))
    app_rt = os.path.join(root, "Runtime", "native", "selfhost_app_rt.c")
    if not os.path.exists(noqeri):
        print(f"ERROR: noqeri not found at {noqeri}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory() as td:
        nq_src = os.path.join(td, "bench10k.noqeri")
        nq_lines, n_fns = gen_noqeri_10k(nq_src, args.lines)
        nq_obj = os.path.join(td, "bench10k.o")
        nq_exe = os.path.join(td, "bench10k_nq")

        rc, chk_ms, chk_rss, _, err = run_measured([noqeri, "check", nq_src], td)
        assert rc == 0, f"noqeri check failed: {err}"
        rc, cmp_ms, cmp_rss, _, err = run_measured([noqeri, "compile", nq_src, nq_obj], td)
        assert rc == 0, f"noqeri compile failed: {err}"
        rc, lnk_ms, _, _, err = run_measured(
            ["gcc", "-O2", "-no-pie", "-z", "noexecstack", app_rt, nq_obj, "-o", nq_exe], td
        )
        assert rc == 0, f"gcc link failed: {err}"
        rc, _, _, expected_out, _ = run_measured([nq_exe], td)
        assert rc == 0
        expected_val = expected_out.strip()

        rows = [
            (f"Noqeri check ({nq_lines}L)", chk_ms, chk_rss, "PASS"),
            (f"Noqeri NIR compile ({nq_lines}L)", cmp_ms, cmp_rss, "PASS"),
            (f"Noqeri compile+link ({nq_lines}L)", cmp_ms + lnk_ms, cmp_rss, "PASS"),
        ]

        if shutil.which("gcc"):
            c_src = os.path.join(td, "bench10k.c")
            c_exe = os.path.join(td, "bench10k_c")
            clines = gen_c_10k(c_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["gcc", "-O2", c_src, "-o", c_exe], td)
            assert rc == 0
            _, _, _, out, _ = run_measured([c_exe], td)
            assert out.strip() == expected_val, f"C mismatch {out.strip()} != {expected_val}"
            rows.append((f"C gcc -O2 ({clines}L)", dt, rss, "PASS"))

        if shutil.which("g++"):
            cpp_src = os.path.join(td, "bench10k.cpp")
            cpp_exe = os.path.join(td, "bench10k_cpp")
            cpplines = gen_c_10k(cpp_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["g++", "-O2", cpp_src, "-o", cpp_exe], td)
            assert rc == 0
            _, _, _, out, _ = run_measured([cpp_exe], td)
            assert out.strip() == expected_val
            rows.append((f"C++ g++ -O2 ({cpplines}L)", dt, rss, "PASS"))

        if shutil.which("rustc"):
            rs_src = os.path.join(td, "bench10k.rs")
            rs_exe = os.path.join(td, "bench10k_rs")
            rlines = gen_rust_10k(rs_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["rustc", "-O", rs_src, "-o", rs_exe], td)
            assert rc == 0
            _, _, _, out, _ = run_measured([rs_exe], td)
            assert out.strip() == expected_val
            rows.append((f"Rust rustc -O ({rlines}L)", dt, rss, "PASS"))

        if shutil.which("go"):
            go_dir = os.path.join(td, "go10k")
            os.makedirs(go_dir)
            glines = gen_go_10k(go_dir, n_fns)
            go_exe = os.path.join(go_dir, "bench10k_go")
            rc, dt, rss, _, _ = run_measured(["go", "build", "-o", go_exe, "."], go_dir)
            assert rc == 0
            _, _, _, out, _ = run_measured([go_exe], go_dir)
            assert out.strip() == expected_val
            rows.append((f"Go build ({glines}L)", dt, rss, "PASS"))

        print(f"Checksum verified across all languages: {expected_val}")
        print(f"{'Compiler / Mode':<36} {'Time (ms)':>12} {'Peak RSS (MB)':>14} {'Status':>8}")
        print("-" * 74)
        for name, dt, rss, st in rows:
            print(f"{name:<36} {dt:>12.2f} {rss:>14.2f} {st:>8}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
