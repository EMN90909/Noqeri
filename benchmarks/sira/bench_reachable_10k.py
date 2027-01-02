#!/usr/bin/env python3
"""
Honest 10,000+ / 25,000+ reachable-line stress & compile-speed benchmark comparing
Noqeri (selfhost NIR check, compile, zero-libc build-exe, and Sira cold/warm builds)
against C (gcc -O2, clang -O2), C++ (g++ -O2), Rust (rustc -O), and Go (go build).
Every generated function is reachable and summed into main's verified checksum.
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


def gen_noqeri_reachable(path, lines_target=10_000):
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


def gen_c_reachable(path, n_fns):
    parts = ["#include <stdio.h>\n#include <stdint.h>\n"]
    for i in range(n_fns):
        parts.append(
            f"__attribute__((noinline)) static int64_t c_fn_{i}(int64_t x) {{\n"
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


def gen_rust_reachable(path, n_fns):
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


def gen_go_reachable(dir_path, n_fns):
    with open(os.path.join(dir_path, "go.mod"), "w") as f:
        f.write("module bench10k\ngo 1.21\n")
    parts = ['package main\nimport "fmt"\n']
    for i in range(n_fns):
        parts.append(
            f"//go:noinline\nfunc go_fn_{i}(x int64) int64 {{\n"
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
    sira = os.environ.get("SIRA_BIN", os.path.join(root, "build-selfhost-native", "sira"))
    app_rt = os.path.join(root, "Runtime", "native", "selfhost_app_rt.c")
    if not os.path.exists(noqeri):
        print(f"ERROR: noqeri not found at {noqeri}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory() as td:
        nq_src = os.path.join(td, "bench10k.noqeri")
        nq_lines, n_fns = gen_noqeri_reachable(nq_src, args.lines)
        nq_obj = os.path.join(td, "bench10k.o")
        nq_exe = os.path.join(td, "bench10k_nq")
        nq_standalone = os.path.join(td, "bench10k_standalone")

        rc, chk_ms, chk_rss, _, err = run_measured([noqeri, "check", nq_src], td)
        assert rc == 0, f"noqeri check failed: {err}"

        rc, cmp_ms, cmp_rss, _, err = run_measured([noqeri, "compile", nq_src, nq_obj], td)
        assert rc == 0, f"noqeri compile failed: {err}"

        rc, lnk_ms, _, _, err = run_measured(
            ["gcc", "-O2", "-no-pie", "-z", "noexecstack", app_rt, nq_obj, "-o", nq_exe], td
        )
        assert rc == 0, f"gcc link failed: {err}"
        rc, run_ms, _, expected_out, _ = run_measured([nq_exe], td)
        assert rc == 0
        expected_val = expected_out.strip()

        rc, exe_ms, exe_rss, _, err = run_measured([noqeri, "build-exe", nq_src, "-o", nq_standalone], td)
        assert rc == 0, f"noqeri build-exe failed: {err}"
        rc, st_run_ms, _, st_out, _ = run_measured([nq_standalone], td)
        assert rc == 0 and st_out.strip() == expected_val, f"standalone mismatch: {st_out.strip()} != {expected_val}"

        rows = [
            (f"Noqeri check ({nq_lines}L)", chk_ms, 0.0, 0.0, chk_rss, "PASS"),
            (f"Noqeri NIR compile .o ({nq_lines}L)", cmp_ms, 0.0, os.path.getsize(nq_obj) / 1024.0, cmp_rss, "PASS"),
            (f"Noqeri build-exe 0-libc ({nq_lines}L)", exe_ms, st_run_ms, os.path.getsize(nq_standalone) / 1024.0, exe_rss, "PASS"),
            (f"Noqeri compile+gcc link ({nq_lines}L)", cmp_ms + lnk_ms, run_ms, os.path.getsize(nq_exe) / 1024.0, cmp_rss, "PASS"),
        ]

        # Also benchmark Sira cold & warm build on the exact same 10k+ reachable project!
        if os.path.exists(sira):
            sdir = os.path.join(td, "sira_10k")
            os.makedirs(os.path.join(sdir, "src"), exist_ok=True)
            with open(os.path.join(sdir, "project.nqon"), "w") as f:
                f.write('name: "sira10k"\nversion: "0.1.0"\nkind: "app"\n')
            shutil.copy(nq_src, os.path.join(sdir, "src", "main.noqeri"))
            rc, s_cold, s_rss, out_c, err_c = run_measured([sira, "build", "--json"], sdir)
            assert rc == 0 and '"cached":false' in out_c, f"sira cold build failed: {out_c} {err_c}"
            s_bin = os.path.join(sdir, "target", "linux", "debug", "sira10k")
            rc, s_run, _, s_out, _ = run_measured([s_bin], sdir)
            assert rc == 0 and s_out.strip() == expected_val
            rc, s_warm, s_wrss, out_w, _ = run_measured([sira, "build", "--json"], sdir)
            assert rc == 0 and '"cached":true' in out_w
            rows.append((f"Sira build cold ({nq_lines}L)", s_cold, s_run, os.path.getsize(s_bin) / 1024.0, s_rss, "PASS"))
            rows.append((f"Sira build warm ({nq_lines}L)", s_warm, s_run, os.path.getsize(s_bin) / 1024.0, s_wrss, "PASS"))

        if shutil.which("gcc"):
            c_src = os.path.join(td, "bench10k.c")
            c_exe = os.path.join(td, "bench10k_c")
            clines = gen_c_reachable(c_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["gcc", "-O2", c_src, "-o", c_exe], td)
            assert rc == 0
            _, rdt, _, out, _ = run_measured([c_exe], td)
            assert out.strip() == expected_val, f"C gcc mismatch {out.strip()} != {expected_val}"
            rows.append((f"C gcc -O2 ({clines}L)", dt, rdt, os.path.getsize(c_exe) / 1024.0, rss, "PASS"))

        if shutil.which("clang"):
            cl_src = os.path.join(td, "bench10k_clang.c")
            cl_exe = os.path.join(td, "bench10k_clang")
            cllines = gen_c_reachable(cl_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["clang", "-O2", cl_src, "-o", cl_exe], td)
            assert rc == 0
            _, rdt, _, out, _ = run_measured([cl_exe], td)
            assert out.strip() == expected_val, f"C clang mismatch {out.strip()} != {expected_val}"
            rows.append((f"C clang -O2 ({cllines}L)", dt, rdt, os.path.getsize(cl_exe) / 1024.0, rss, "PASS"))

        if shutil.which("g++"):
            cpp_src = os.path.join(td, "bench10k.cpp")
            cpp_exe = os.path.join(td, "bench10k_cpp")
            cpplines = gen_c_reachable(cpp_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["g++", "-O2", cpp_src, "-o", cpp_exe], td)
            assert rc == 0
            _, rdt, _, out, _ = run_measured([cpp_exe], td)
            assert out.strip() == expected_val
            rows.append((f"C++ g++ -O2 ({cpplines}L)", dt, rdt, os.path.getsize(cpp_exe) / 1024.0, rss, "PASS"))

        if shutil.which("rustc"):
            rs_src = os.path.join(td, "bench10k.rs")
            rs_exe = os.path.join(td, "bench10k_rs")
            rlines = gen_rust_reachable(rs_src, n_fns)
            rc, dt, rss, _, _ = run_measured(["rustc", "-O", rs_src, "-o", rs_exe], td)
            assert rc == 0
            _, rdt, _, out, _ = run_measured([rs_exe], td)
            assert out.strip() == expected_val
            rows.append((f"Rust rustc -O ({rlines}L)", dt, rdt, os.path.getsize(rs_exe) / 1024.0, rss, "PASS"))

        if shutil.which("go"):
            go_dir = os.path.join(td, "go10k")
            os.makedirs(go_dir)
            glines = gen_go_reachable(go_dir, n_fns)
            go_exe = os.path.join(go_dir, "bench10k_go")
            rc, dt, rss, _, _ = run_measured(["go", "build", "-o", go_exe, "."], go_dir)
            assert rc == 0
            _, rdt, _, out, _ = run_measured([go_exe], go_dir)
            assert out.strip() == expected_val
            rows.append((f"Go build ({glines}L)", dt, rdt, os.path.getsize(go_exe) / 1024.0, rss, "PASS"))

        print(f"Checksum verified across all languages ({n_fns} reachable functions): {expected_val}")
        print(f"{'Compiler / Mode':<38} {'Compile (ms)':>12} {'Run (ms)':>10} {'Bin (KB)':>10} {'RSS (MB)':>10} {'Status':>8}")
        print("-" * 92)
        for name, dt, rdt, kb, rss, st in rows:
            print(f"{name:<38} {dt:>12.2f} {rdt:>10.2f} {kb:>10.1f} {rss:>10.2f} {st:>8}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
