# 24 — Selfhost NIR Subsystems, Optimizer Capacity & Default Compiler Migration

## Overview
- Implemented **Leash**, **Etch**, **Loom**, **Swarm**, **Spark (WGSL)**, **REV**, and **Selfhost LLVM IR emission** directly in pure Noqeri (`Compiler/selfhost/`), wiring them into the selfhost compiler binary alongside the native x86-64/AArch64 NIR backends.
- Fixed the selfhost optimizer 131,072 -> 262,144 instruction capacity bound mismatch when expanding `Compiler/selfhost/native-codegen-sources.txt` to 43 modules, added intra-block SIB load reuse and zero-copy dispatch slice lowering in `Compiler/selfhost/native_x64.noqeri`, and added REV compiler memory barriers in `Include/noqeri/direct_llvm.hpp`.
- Migrated default developer build/test/bootstrap/benchmark workflows and CI gates from the C++ compiler (`build/noqeri`) to **Selfhost NIR (`noqeri-stage4-native`)**, keeping the C++ compiler strictly as an opt-in oracle/fallback.

---

## Key Changes

### 1. Pure-Noqeri Compiler Subsystems (`Compiler/selfhost/`)
Added 7 pure-Noqeri compiler modules to `Compiler/selfhost/native-codegen-sources.txt` (43 files total) and wired them through `nqNativeMainDispatch` (modes 1–5) and exported helpers in `Compiler/selfhost/native_pipeline.noqeri`:
- `Compiler/selfhost/leash.noqeri`: Ownership, borrow, escape, and alias-scope verifier over NIR.
- `Compiler/selfhost/etch.noqeri`: Compile-time constant & array-length propagation and redundant `BoundsCheck` elimination.
- `Compiler/selfhost/loom.noqeri`: Structured concurrency verifier (`loom_spawn`, `loom_join`, `loom_lock`, `loom_unlock`, `loom_send`, `loom_recv`).
- `Compiler/selfhost/swarm.noqeri`: Data-parallel kernel planner and disjoint-write verifier.
- `Compiler/selfhost/spark.noqeri`: `@compute @workgroup_size(64)` WGSL emitter over NIR.
- `Compiler/selfhost/rev.noqeri`: Effect classification, NIR effect ordering/digest analysis, and `"NQREV2\0\0"` trace header validation.
- `Compiler/selfhost/llvm_emitter.noqeri`: Pure-Noqeri LLVM IR emitter with Leash `!alias.scope` metadata, REV `asm sideeffect "", "~{memory}"()` memory barriers, and complete `isTarget[]` jump-target label generation.

### 2. Selfhost Optimizer, x86-64 Codegen & Direct LLVM Fixes
- `Compiler/selfhost/optimizer.noqeri`: Expanded scratch and jump-target array bounds from `131072` to `262144` (matching `pipeline`/`native_pipeline`). Adding the 7 subsystem modules pushed the compiler past 131,072 NIR instructions, causing `isTarget[pc]` in `CopyPropAndFoldWithScratch` to miss higher loop headers and miscompile `nqA64AddSym`; restoring capacity to `262144` resolved this cleanly.
- `Compiler/selfhost/native_x64.noqeri`:
  - Added intra-block `lastSibValid` SIB load reuse in `PtrAdd + LoadMemory` fusion (invalidated at labels, targets, memory/register stores, calls/effect calls, and jumps).
  - Elided redundant `mov reg, reg` when `srcHw == poolHw` in `nqX64StoreSsaDest`.
  - Preserved `poolSsa` and `lastSibValid` across conditional `Branch`/`fusedBranch` fall-throughs.
  - Registered `symNativeMainDispatchId` (`nqNativeMainDispatch`) for raw C-ABI pointer-to-slice conversion.
- `Include/noqeri/direct_llvm.hpp`: Wrapped `NirOp::EffectCall` in `call void asm sideeffect "", "~{memory}"()` compiler barriers to prevent cross-effect reordering.
- `Compiler/bootstrap/web_native_app.hpp`: Marked `receiveAppRequest` `[[maybe_unused]]` so Linux `-Werror=unused-function` builds pass while non-Linux platforms retain the helper.

### 3. Selfhost Native CLI & Runtime (`Runtime/native/`)
- `Runtime/native/selfhost_app_rt.c`: Added POSIX `pthread` `noqeri_swarm_run` and `"NQREV2\0\0"` `nq_rev_record_effect` / `nq_rev_replay_effect` hooks.
- `Runtime/native/selfhost_native_rt.c`: Added standalone CLI subcommands `--version`, `targets`, `--selftest` / `selftest`, `check`, `compile-llvm`, `compute-wgsl`, `rev verify|record|replay`, `swarm`, `build-exe` (`--freestanding` naked `_start` syscall stub -> ~4.4 KB static ELF, `--static`, `--rev`, `--backend=llvm`, `--bench-timed`, `-DNQ_APP_NO_MAIN` auto-detection, `-Wl,-z,noexecstack`), and `run`.

### 4. Default Compiler Migration (C++ -> Selfhost NIR)

| Component / Workflow | Before | After |
|---|---|---|
| `scripts/build.sh` | Built C++ `build/noqeri` by default | Bootstraps **Selfhost NIR** by default; C++ is opt-in (`--with-cpp-oracle` / `NOQERI_WITH_CPP_ORACLE=1` / `NOQERI_BOOTSTRAP_MODEL=nqri`) |
| `scripts/bootstrap-native.sh` | Required `build-werror/noqeri` for `check` | Bootstraps Stage 2 -> 5 via **Selfhost NIR** + validates `check`, `rev verify`, `swarm`, `compile-llvm`, `compute-wgsl`; C++ oracle opt-in via `--use-cpp-oracle` |
| `scripts/test_core.sh` | Checked via C++ `$NQ` only | Runs **Selfhost NIR** primary checks first, plus optional C++ `$NQ` oracle checks |
| `Makefile` | `build`/`test` invoked C++ CMake build | `build`/`test` default to **Selfhost NIR** (`bootstrap-native.sh` + `test_core.sh`); `cpp-oracle` / `doctor` / `install` keep C++ available |
| `benchmarks/suite/rebuild_and_benchmark.py` | Built Selfhost `boot` with GCC CRT wrapper | Uses `noqeri-stage4-native build-exe --freestanding` for `boot` (~4.4 KB static ELF) |
| `.github/workflows/compiler-speed.yml` | Measured C++ Stage-2 vs Stage-3 | Adds `Selfhost NIR bootstrap & native compile speed gate` |
| `.github/workflows/rev.yml` | Built C++ REV suite only | Adds Selfhost NIR `check` and `rev verify` checks |
| `.github/workflows/stage2-rebuild-candidate.yml` | Failed `git rebase --autostash` on dirty worktrees | Cleans dirty seed/worktree state before `git rebase origin/main` |
| `README.md` | Quick Start invoked C++ `noqeri` first | Quick Start leads with `scripts/bootstrap-native.sh` and `noqeri-stage4-native` |
| `Compiler/selfhost/trusted-stage2-native.{o,sha256}` | Previous seed (`1339679` bytes pending) | Updated pinned Stage-2 seed (`7697c7b7846506ae1de37fc4cd618071edffb9c69d92f32092327dd15753383f`) |

---

## Local Verification Summary
- **Bootstrap Determinism (`bash scripts/bootstrap-native.sh` & `--use-cpp-oracle`)**:
  - Stage 4 & 5 Object SHA-256: `7697c7b7846506ae1de37fc4cd618071edffb9c69d92f32092327dd15753383f` (100% bit-for-bit identical, `1339679` bytes)
  - Stage 4 & 5 Binary SHA-256: `3a5792520de05001f147057bf2f3b984e07bc20af36084e3e52c68079e1004a6` (100% bit-for-bit identical)
- **Safety & Target Suites**:
  - `./scripts/verify_no_gc_symbols.sh build-selfhost-native/noqeri-stage4-native`: PASS (no GC symbols)
  - `./scripts/test_core.sh`: PASS
  - `./tests/selfhost_rev_arm64_test.sh`: PASS (x86-64 + QEMU AArch64 + undeclared-effect fail-closed + OOB/mutation trap verification)
  - `ctest --test-dir build-werror -R "^noqeri-(rev|selfhost|nir|compiler|core|abi|diagnostics|bootstrap|stdlib|cli)"`: 5/5 PASS; `noqeri-leash-runtime`, `noqeri-etch-toolchain`, `noqeri-leash-verifier`, `noqeri-direct-llvm` PASS (`noqeri-direct-llvm-aot` failed locally only due to missing `lld` for `-fuse-ld=lld`).
- **Local Benchmarks (`rebuild_and_benchmark.py --suite all`)**:
  - `boot`: `0.000302 s` (`384 KB` RSS, `4.4 KB` bin) vs `C gcc -O3` `0.002088 s`
  - `bandwidth`: `0.072429 s` (`3.71 GB/s`) vs `C gcc -O3` `0.076883 s` (`3.49 GB/s`), `Rust -O3` `0.069751 s`
  - `modulo_heavy`: `0.036621 s` vs `C gcc -O3` `0.116843 s` (`3.19x` faster), `Rust -O3` `0.120978 s`
  - `matrix_heavy`: `0.093281 s` vs `C gcc -O3` `0.089656 s`, `Rust -O3` `0.078952 s`
  - `sort_heavy`: `0.018973 s` vs `C gcc -O3` `0.012688 s`, `Rust -O3` `0.013254 s`
  - `image_heavy`: `0.010821 s` vs `C gcc -O3` `0.007823 s`, `Rust -O3` `0.007624 s`
