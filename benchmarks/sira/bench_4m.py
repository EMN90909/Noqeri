#!/usr/bin/env python3
"""
Honest workspace-scale Sira benchmark.
Explicitly separates:
  - Total generated workspace lines vs. actually REACHABLE lines compiled from main.noqeri
  - Cold compile+link time vs. warm cache hit time vs. incremental rebuild time
  - Program startup/boot time (binary execution, clearly labeled as NOT compile time)
Every reachable module is imported and called in main()'s verified checksum.
"""
import argparse
import os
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


def generate_workspace(root_dir, workspace_lines=100_000, reachable_modules=60, funcs_per_reachable=20):
    src_dir = os.path.join(root_dir, "src")
    os.makedirs(src_dir, exist_ok=True)
    with open(os.path.join(root_dir, "project.nqon"), "w") as f:
        f.write('name: "bench_sira_ws"\nversion: "0.1.0"\nkind: "app"\n')

    # Core modules: schema.noqeri, ffi.noqeri, effects.noqeri
    schema_src = (
        "// @lse(migrate=true)\n"
        "record StateV1 {\n    id: i32\n}\n"
        "record StateV2 {\n    id: int\n    rev: int\n}\n"
        "export function schema_ver(): int { return 2 }\n"
    )
    ffi_src = (
        '// @tib(own=borrowed)\n'
        '@abi("C") extern function strlen(s: *u8): usize\n'
        "export function ffi_tag(): int { return 7 }\n"
    )
    effects_src = (
        "// @roc(caps=clock)\n"
        "// @rev(mode=deterministic)\n"
        "export function effect_tick(x: int): int { return x + 1 }\n"
    )
    api_src = (
        'import "schema.noqeri"\nimport "ffi.noqeri"\nimport "effects.noqeri"\n'
        "export function api_compute(v: int): int {\n"
        "    return schema_ver() + ffi_tag() + effect_tick(v)\n}\n"
    )
    leaf_src = (
        'import "api.noqeri"\n'
        "function leaf_internal(): int { return 10 }\n"
        "export function leaf_entry(): int { return api_compute(leaf_internal()) }\n"
    )
    for fn, txt in [
        ("schema.noqeri", schema_src),
        ("ffi.noqeri", ffi_src),
        ("effects.noqeri", effects_src),
        ("api.noqeri", api_src),
        ("leaf.noqeri", leaf_src),
    ]:
        with open(os.path.join(src_dir, fn), "w") as f:
            f.write(txt)

    reachable_lines = sum(t.count("\n") for t in [schema_src, ffi_src, effects_src, api_src, leaf_src])

    # Reachable module DAG: two branches (0..half-1 depending on leaf, half..reachable_modules-1 independent) both summed in main.noqeri!
    half = reachable_modules // 2
    expected_a = (2 + 7 + (10 + 1))
    expected_b = 0
    for idx in range(reachable_modules):
        mod_path = os.path.join(src_dir, f"rmod_{idx:04d}.noqeri")
        if idx == 0:
            imp = 'import "leaf.noqeri"\n'
            prev_call = "leaf_entry()"
            acc = expected_a
        elif idx == half:
            imp = ""
            prev_call = "0"
            acc = 0
        else:
            imp = f'import "rmod_{(idx - 1):04d}.noqeri"\n'
            prev_call = f"rmod_{(idx - 1)}_sum()"
            acc = expected_a if idx < half else expected_b
        fns = []
        for k in range(funcs_per_reachable):
            x = (idx + k) % 13
            a = x + (k % 17) + 1
            acc += a * 2 - ((k % 5) + 1)
            fns.append(
                f"function rfn_{idx}_{k}(x: int): int {{\n"
                f"    let a: int = x + {(k % 17) + 1}\n"
                f"    return a * 2 - {(k % 5) + 1}\n"
                f"}}\n"
            )
        if idx < half:
            expected_a = acc % 100000
        else:
            expected_b = acc % 100000
        calls = "\n".join(f"    acc = acc + rfn_{idx}_{k}({(idx + k) % 13})" for k in range(funcs_per_reachable))
        content = (
            f"{imp}"
            + "".join(fns)
            + f"export function rmod_{idx}_sum(): int {{\n"
            + f"    let acc: int = {prev_call}\n"
            + f"{calls}\n"
            + "    return acc % 100000\n"
            + "}\n"
        )
        with open(mod_path, "w") as f:
            f.write(content)
        reachable_lines += content.count("\n")

    expected = (expected_a + expected_b) % 100000
    main_src = (
        f'import "rmod_{(half - 1):04d}.noqeri"\n'
        f'import "rmod_{(reachable_modules - 1):04d}.noqeri"\n'
        f"print((rmod_{(half - 1)}_sum() + rmod_{(reachable_modules - 1)}_sum()) % 100000)\n"
    )
    with open(os.path.join(src_dir, "main.noqeri"), "w") as f:
        f.write(main_src)
    reachable_lines += main_src.count("\n")

    # Optional additional workspace background modules (clearly counted separately from reachable_lines!)
    total_workspace_lines = reachable_lines
    bg_idx = 0
    if workspace_lines > reachable_lines:
        lines_per_bg = 2000
        bg_fn_block = "\n".join(
            [f"export function bg_fn_{k}(a: int): int {{ return a + {k} }}" for k in range(lines_per_bg - 2)]
        )
        while total_workspace_lines < workspace_lines:
            bg_path = os.path.join(src_dir, f"bg_mod_{bg_idx:04d}.noqeri")
            content = f'import "api.noqeri"\nexport function bg_{bg_idx}_id(): int {{ return {bg_idx} }}\n{bg_fn_block}\n'
            with open(bg_path, "w") as f:
                f.write(content)
            total_workspace_lines += content.count("\n")
            bg_idx += 1

    return total_workspace_lines, reachable_lines, reachable_modules + 6, bg_idx, expected


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--lines", type=int, default=100_000, help="Target minimum reachable lines")
    parser.add_argument("--reachable-modules", type=int, default=120, help="Reachable transitive modules compiled from main")
    parser.add_argument("--funcs-per-mod", type=int, default=170, help="Functions per reachable module")
    parser.add_argument("--iters", type=int, default=1)
    args = parser.parse_args()

    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    sira = os.environ.get("SIRA_BIN", os.path.join(root, "build-selfhost-native", "sira"))
    if not os.path.exists(sira):
        print(f"ERROR: sira not found at {sira}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory() as td:
        t_gen = time.perf_counter()
        ws_lines, reach_lines, reach_mods, bg_mods, expected_sum = generate_workspace(
            td, args.lines, args.reachable_modules, args.funcs_per_mod
        )
        gen_s = time.perf_counter() - t_gen
        reach_pct = (100.0 * reach_lines / ws_lines) if ws_lines else 100.0
        print(
            f"Generated workspace in {gen_s:.2f}s: "
            f"reachable={reach_lines:,} lines ({reach_mods} modules compiled from main, {reach_pct:.1f}% reachable), "
            f"total_workspace={ws_lines:,} lines (+{bg_mods} unreachable background modules)"
        )

        # Initial cold build (compile + link all reachable modules)
        rc, cold_ms, cold_rss, _, err = measure_cmd([sira, "build"], td)
        if rc != 0:
            print(f"Cold build failed ({rc}): {err}", file=sys.stderr)
            return 1
        print(f"Cold build (reachable={reach_lines:,}L): {cold_ms:.2f} ms, maxRSS={cold_rss:.2f} MB")

        # Program startup/boot time + exact runtime checksum verification (explicitly separate from compile time!)
        exe_path = os.path.join(td, "target", "linux", "debug", "bench_sira_ws")
        boot_lat = []
        for _ in range(args.iters):
            rc, dt, _, out, _ = measure_cmd([exe_path], td)
            assert rc == 0, f"Compiled binary exited {rc}"
            assert out.strip() == str(expected_sum), f"Reachable checksum mismatch: got {out.strip()!r}, expected {expected_sum}"
            boot_lat.append(dt)
        print(f"Program startup/boot (NOT compile time, checksum={expected_sum} verified, n={args.iters}): p50={pct(boot_lat, 50):.2f}ms")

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
            f"Warm check (reachable={reach_lines:,}L, n={args.iters}): p50={pct(warm_check_lat, 50):.2f}ms "
            f"p95={pct(warm_check_lat, 95):.2f}ms maxRSS={max(warm_check_rss):.2f}MB"
        )
        print(
            f"Warm cache-hit build (n={args.iters}): p50={pct(warm_build_lat, 50):.2f}ms "
            f"p95={pct(warm_build_lat, 95):.2f}ms maxRSS={max(warm_build_rss):.2f}MB"
        )

        # 5 incremental edit scenarios on REACHABLE modules with real semantic mutations
        scenarios = [
            (
                "isolated_leaf_edit",
                lambda v: [
                    (
                        os.path.join(td, "src", "leaf.noqeri"),
                        f'import "api.noqeri"\nfunction leaf_internal(): int {{ return {v} }}\nexport function leaf_entry(): int {{ return api_compute(leaf_internal()) }}\n',
                    )
                ],
            ),
            (
                "public_api_change",
                lambda v: [
                    (
                        os.path.join(td, "src", "api.noqeri"),
                        f'import "schema.noqeri"\nimport "ffi.noqeri"\nimport "effects.noqeri"\nexport function api_compute(v: int, bonus: int): int {{\n    return schema_ver() + ffi_tag() + effect_tick(v) + bonus\n}}\n',
                    ),
                    (
                        os.path.join(td, "src", "leaf.noqeri"),
                        f'import "api.noqeri"\nfunction leaf_internal(): int {{ return 10 }}\nexport function leaf_entry(): int {{ return api_compute(leaf_internal(), {v}) }}\n',
                    ),
                ],
            ),
            (
                "lse_schema_change",
                lambda v: [
                    (
                        os.path.join(td, "src", "schema.noqeri"),
                        f"// @lse(migrate=true)\nrecord StateV1 {{\n    id: i32\n}}\nrecord StateV2 {{\n    id: int\n    rev: int\n    tag: int\n}}\nexport function schema_ver(): int {{ return {v} }}\n",
                    )
                ],
            ),
            (
                "tib_ffi_change",
                lambda v: [
                    (
                        os.path.join(td, "src", "ffi.noqeri"),
                        f'// @tib(own=borrowed)\n@abi("C") extern function strlen(s: *u8): usize\n// @tib(own=borrowed)\n@abi("C") extern function strnlen(s: *u8, maxlen: usize): usize\nexport function ffi_tag(): int {{ return {v} }}\n',
                    )
                ],
            ),
            (
                "roc_rev_effect_change",
                lambda v: [
                    (
                        os.path.join(td, "src", "effects.noqeri"),
                        f"// @roc(caps=clock,network)\n// @rev(mode=record)\nexport function effect_tick(x: int): int {{ return x + {v} }}\n",
                    )
                ],
            ),
        ]

        print("\nScenario                  | Check p50/p95 (ms) | Rebuild p50/p95 (ms) | Speedup vs Cold | Build RSS")
        print("-" * 98)
        for name, make_edits in scenarios:
            chk_t, chk_r, bld_t, bld_r = [], [], [], []
            for it in range(1, args.iters + 1):
                for p, txt in make_edits(it + 10):
                    with open(p, "w") as f:
                        f.write(txt)
                rc, dt, rss, out, _ = measure_cmd([sira, "build", "--json"], td)
                assert rc == 0 and '"cached":false' in out, f"{name} expected cache invalidation, got {out}"
                bld_t.append(dt)
                bld_r.append(rss)

                rc, dt, rss, _, _ = measure_cmd([sira, "check"], td)
                assert rc == 0, f"{name} check failed"
                chk_t.append(dt)
                chk_r.append(rss)

            reb_p50 = pct(bld_t, 50)
            speedup = (cold_ms / reb_p50) if reb_p50 > 0 else 0.0
            print(
                f"{name:<25} | {pct(chk_t,50):6.2f} / {pct(chk_t,95):6.2f}   | "
                f"{reb_p50:6.2f} / {pct(bld_t,95):6.2f}     | "
                f"{speedup:6.2f}x         | {max(bld_r):6.2f} MB"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
