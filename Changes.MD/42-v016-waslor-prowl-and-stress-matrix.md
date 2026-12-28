# 42 — v0.1.6 Public Release, Pure-Noqeri Waslor/Prowl CLI & Multi-Arch Stress Matrix

## Summary
- **Pure-Noqeri `waslor build` & `run prowl`** (`Compiler/selfhost/cli_pure.noqeri`):
  - Implemented `waslor build`, `waslor status`, and `run prowl` (bypassing Sira delegation for `run prowl`) in pure Noqeri using `nq_sys_execve` + `curl` with `WASLOR_URL`/`WASLOR_TOKEN`/`PROWL_URL`/`PROWL_TOKEN` and `$HOME/.noqeri/credentials.nqon`.
  - Removed temporary C++ CLI handling from `Compiler/bootstrap/cli_host.cpp`.
- **Waslor & Prowl Integration**:
  - Updated `EMN90909/Waslor` (`internal/gantry/server.go`, commit `5112c46`) to expose `/api/v1/builds` alongside `/api/v1/compile` (`go test ./...` passing).
  - Verified `EMN90909/Prowl` `POST /api/v1/tunnels` and `go test ./...` passing.
- **Compiler & Runtime Fixes**:
  - `Include/noqeri/direct_llvm.hpp`: fixed float-to-integer range check (`fcmp ogt (lo - 1.0)` and `fcmp olt hi`) before `fptosi`/`fptoui`, restoring `-O0`/`-O3` parity on `tests/native_float_casts.noqeri` and trapping on `tests/native_float_cast_invalid_i8.noqeri`.
  - `Compiler/selfhost/semantic_program.noqeri`: allowed integer literal (and unary negated integer literal) coercion to narrow integer return types (`nqAstInteger()`).
  - `Lib/std/render3d_accel.noqeri`: added `// @tib(own=borrowed)` before `nq_graphics_clear_argb32`.
  - `CMakeLists.txt`: updated `install(FILES ...)` rules to install existing `Brand/noqeri-emblem.svg` and `Brand/noqeri-banner.txt` instead of missing `Brand/noqeri-logo.webp` / `Brand/noqeri-mark.png`.
  - `tests/native_division_matrix.py`: accepted `sys.argv[1]` compiler path instead of hardcoding `build-native/noqeri`.
- **Multi-Arch Stress, Differential Parity & Security Matrix**:
  - Added `scripts/stress_differential_suite.py` covering float-to-int traps, division matrix (`376/376`), narrow arithmetic (`-O0`/`-O3`), `emit-c` under `-fsanitize=address,undefined`, REV record/replay determinism, 25-case parser/NIR fuzzing, Selfhost NIR / SHLite compile latency, and live HTTP E2E tests for `waslor build` and `run prowl`.
  - Added `.github/workflows/stress-benchmark-matrix.yml` covering `ubuntu-24.04` (x64), `ubuntu-24.04-arm` (arm64), `macos-15` (arm64), `windows-latest` (x64 + `noqeri-mcp-stdio`), and `ubuntu-24.04` + QEMU (`aarch64`, `riscv64`, `i386` with `gcc-multilib`).
- **Release**:
  - Published public GitHub release `v0.1.6`.
