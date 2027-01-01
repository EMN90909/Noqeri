#!/usr/bin/env python3
import argparse
import os
import resource
import subprocess
import sys
import tempfile
import time


def measure_cmd(cmd, cwd):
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


def pct(vals, p):
    s = sorted(vals)
    if not s:
        return 0.0
    idx = min(len(s) - 1, max(0, int(round((p / 100.0) * (len(s) - 1)))))
    return s[idx]


def generate_4m_workspace(root_dir, target_lines=4_000_000):
    src_dir = os.path.join(root_dir, "src")
    os.makedirs(src_dir, exist_ok=True)
    with open(os.path.join(root_dir, "project.nqon"), "w") as f:
        f.write('name: "bench4m"\nversion: "0.1.0"\nkind: "app"\n')

    # 2000 modules x 2000 lines = 4,000,000 lines
    num_modules = max(20, target_lines // 2000)
    lines_per_mod = target_lines // num_modules

    # Core modules: schema.noqeri, ffi.noqeri, effects.noqeri
    with open(os.path.join(src_dir, "schema.noqeri"), "w") as f:
        f.write("// @lse(migrate=true)\nrecord StateV1 {\n    id: i32\n}\n")
        f.write("record StateV2 {\n    id: int\n    rev: int\n}\n")
        f.write("export function schema_ver(): int { return 2 }\n")

    with open(os.path.join(src_dir, "ffi.noqeri"), "w") as f:
        f.write('// @tib(own=borrowed)\n@abi("C") extern function strlen(s: *u8): usize\n')
        f.write("export function ffi_tag(): int { return 7 }\n")

    with open(os.path.join(src_dir, "effects.noqeri"), "w") as f:
        f.write("// @roc(caps=clock)\n// @rev(mode=deterministic)\n")
        f.write("export function effect_tick(x: int): int { return x + 1 }\n")

    # Mid-tier API module
    with open(os.path.join(src_dir, "api.noqeri"), "w") as f:
        f.write('import "schema.noqeri"\nimport "ffi.noqeri"\nimport "effects.noqeri"\n')
        f.write("export function api_compute(v: int): int {\n    return schema_ver() + ffi_tag() + effect_tick(v)\n}\n")

    # Leaf module imported by main
    with open(os.path.join(src_dir, "leaf.noqeri"), "w") as f:
        f.write('import "api.noqeri"\n')
        f.write("function leaf_internal(): int { return 10 }\n")
        f.write("export function leaf_entry(): int { return api_compute(leaf_internal()) }\n")

    # Generate remaining modules to hit target_lines (realistic DAG partitions)
    fn_block = "\n".join(
        [f"export function mfn_{k}(a: int): int {{ return a + {k} }}" for k in range(lines_per_mod - 1)]
    )
    total_lines = 0
    for idx in range(num_modules):
        mod_path = os.path.join(src_dir, f"mod_{idx:04d}.noqeri")
        imp = 'import "api.noqeri"\n' if idx < 200 else f'import "mod_{(idx % 200):04d}.noqeri"\n'
        content = f"{imp}export function mod_{idx}_id(): int {{ return {idx} }}\n{fn_block}\n"
        with open(mod_path, "w") as f:
            f.write(content)
        total_lines += content.count("\n")

    with open(os.path.join(src_dir, "main.noqeri"), "w") as f:
        f.write('import "leaf.noqeri"\nexport function main(): int { return leaf_entry() - 20 }\n')

    return total_lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--lines", type=int, default=4_000_000)
    parser.add_argument("--iters", type=int, default=5)
    args = parser.parse_args()

    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    sira = os.environ.get("SIRA_BIN", os.path.join(root, "build-selfhost-native", "sira"))
    if not os.path.exists(sira):
        print(f"ERROR: sira not found at {sira}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory() as td:
        t_gen = time.perf_counter()
        total_lines = generate_4m_workspace(td, args.lines)
        gen_s = time.perf_counter() - t_gen
        print(f"Generated {total_lines:,} lines across workspace in {gen_s:.2f}s")

        # Initial cold build & warm baseline
        rc, cold_ms, cold_rss, _, err = measure_cmd([sira, "build"], td)
        if rc != 0:
            print(f"Cold build failed ({rc}): {err}", file=sys.stderr)
            return 1
        print(f"Cold build: {cold_ms:.2f} ms, maxRSS={cold_rss:.2f} MB")

        # Warm check & warm build baselines
        warm_check_lat, warm_check_rss = [], []
        warm_build_lat, warm_build_rss = [], []
        for _ in range(args.iters):
            rc, dt, rss, _, _ = measure_cmd([sira, "check"], td)
            assert rc == 0
            warm_check_lat.append(dt)
            warm_check_rss.append(rss)
            rc, dt, rss, out, _ = measure_cmd([sira, "build", "--json"], td)
            assert rc == 0 and '"cached":true' in out
            warm_build_lat.append(dt)
            warm_build_rss.append(rss)

        print(
            f"Warm check (n={args.iters}): p50={pct(warm_check_lat, 50):.2f}ms "
            f"p95={pct(warm_check_lat, 95):.2f}ms maxRSS={max(warm_check_rss):.2f}MB"
        )
        print(
            f"Warm build (n={args.iters}): p50={pct(warm_build_lat, 50):.2f}ms "
            f"p95={pct(warm_build_lat, 95):.2f}ms maxRSS={max(warm_build_rss):.2f}MB"
        )

        # 5 incremental edit scenarios
        scenarios = [
            (
                "isolated_edit",
                os.path.join(td, "src", "leaf.noqeri"),
                'import "api.noqeri"\nfunction leaf_internal(): int {{ return {v} }}\nexport function leaf_entry(): int {{ return api_compute(leaf_internal()) }}\n',
            ),
            (
                "public_api_change",
                os.path.join(td, "src", "api.noqeri"),
                'import "schema.noqeri"\nimport "ffi.noqeri"\nimport "effects.noqeri"\nexport function api_compute(v: int): int {{ return schema_ver() + ffi_tag() + effect_tick(v) + {v} }}\n',
            ),
            (
                "lse_schema_change",
                os.path.join(td, "src", "schema.noqeri"),
                "// @lse(migrate=true)\nrecord StateV1 {{\n    id: i32\n}}\nrecord StateV2 {{\n    id: int\n    rev: int\n}}\nexport function schema_ver(): int {{ return {v} }}\n",
            ),
            (
                "tib_ffi_change",
                os.path.join(td, "src", "ffi.noqeri"),
                '// @tib(own=borrowed)\n@abi("C") extern function strlen(s: *u8): usize\nexport function ffi_tag(): int {{ return {v} }}\n',
            ),
            (
                "roc_rev_effect_change",
                os.path.join(td, "src", "effects.noqeri"),
                "// @roc(caps=clock)\n// @rev(mode=deterministic)\nexport function effect_tick(x: int): int {{ return x + {v} }}\n",
            ),
        ]

        print("\nScenario                  | Check p50/p95 (ms) | Build p50/p95 (ms) | Check RSS | Build RSS")
        print("-" * 92)
        for name, path, tmpl in scenarios:
            chk_t, chk_r, bld_t, bld_r = [], [], [], []
            for it in range(1, args.iters + 1):
                with open(path, "w") as f:
                    f.write(tmpl.format(v=it + 10))
                rc, dt, rss, _, _ = measure_cmd([sira, "check"], td)
                assert rc == 0, f"{name} check failed"
                chk_t.append(dt)
                chk_r.append(rss)

                rc, dt, rss, out, _ = measure_cmd([sira, "build", "--json"], td)
                assert rc == 0 and '"cached":false' in out, f"{name} expected cache invalidation, got {out}"
                bld_t.append(dt)
                bld_r.append(rss)

            print(
                f"{name:<25} | {pct(chk_t,50):6.2f} / {pct(chk_t,95):6.2f}   | "
                f"{pct(bld_t,50):6.2f} / {pct(bld_t,95):6.2f}   | "
                f"{max(chk_r):6.2f} MB | {max(bld_r):6.2f} MB"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
