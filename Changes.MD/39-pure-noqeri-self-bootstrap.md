# 39 — Pure-Noqeri Self-Hosted NIR & SHLite Self-Bootstrap (Zero C/C++/libc)

## Summary
Eliminated all C, C++, `gcc`, `libc`, and external linker dependencies from Noqeri's Linux x86-64 self-hosted NIR and SHLite bootstrap pipeline (`scripts/bootstrap-native.sh`). Both `noqeri-stage4-native` and `noqeri-shlite` now boot, compile, and self-bootstrap purely from `.noqeri` sources into standalone Linux x86-64 `ET_EXEC` ELF64 executables.

## Key Changes
- **Direct ELF64 `ET_EXEC` & Syscall Stub Emitter (`Compiler/selfhost/native_x64.noqeri`)**:
  - Added `nqElfWriteExecutable64` / `nqElfFinishExecutable64`, emitting `PT_LOAD` program headers, `_start` entry trampoline (`argc`, `argv`, `exit`), and inline Linux x86-64 syscall stubs (`nq_sys_*`) plus standalone runtime stubs (`nq_rt_print_i64`, `nq_rt_bounds_trap`, `nq_rt_arena_alloc`, `nq_rt_arena_mark`, `nq_rt_arena_reset`).
  - Fixed 2-arg `slice(ptr, len)` vs `slice(sliceParam, len)` distinction by propagating `param.typeCode` in `Compiler/selfhost/lower.noqeri` and setting `regIsSlice` on slice parameters in `nqNirParameter`.
- **Per-Function Register Reset (`Compiler/selfhost/lower.noqeri`)**:
  - Saved/restored and reset `state.nextRegister = 0` per function in `nqLowerProgram`, keeping max registers per function well below the `131072` codegen cap as the selfhost codebase grows.
- **Pure-Noqeri Runtime & CLI (`Compiler/selfhost/rt_pure.noqeri`, `cli_pure.noqeri`, `shlite_cli.noqeri`)**:
  - Implemented freestanding `mmap`/`read`/`write`/`open`/`close`/`lseek`/`chmod`/`execve`/`exit` syscall wrappers, manifest bundler (`nqPureBundleManifest`), canonicalized recursive local-import loader (`nqPureReadWithLocalImports`), and full CLI dispatch (`--version`, `--selftest`, `check`, `compile`, `build-exe`, `compile-arm64`, `compile-llvm`, `compute-wgsl`, `emit-c`, `fmt [--check]`, `rev`, `swarm`, `continuity`, `sira`/`build`/`run`/`test`/`package`/`doctor`, `compile-manifest`, `compile-manifest-exe`, `shlite`).
- **Pure-Noqeri Bootstrap & Seed (`scripts/bootstrap-native.sh`, `Compiler/selfhost/trusted-stage2-native`)**:
  - Updated `scripts/bootstrap-native.sh` to bootstrap `Stage 2 -> Stage 3 -> Stage 4 -> Stage 5` and `noqeri-shlite` via `compile-manifest-exe` with `c_compiler=none`, `cpp_compiler=none`, `libc=none`.
  - Promoted pure-Noqeri `ET_EXEC` seed (`70a853293b9574f95cb9424889453a472e14bc94a5d75ceb950d83f46b780a11`).
- **C11 Emitter Fixes (`Compiler/selfhost/c_emitter.noqeri`)**:
  - Added strict C11 range-checked traps (`nqCEmitFloatRangeCast`) for float-to-integer casts (`i8`, `u8`, `i16`, `u16`, `i32`, `u32`).
  - Added `slice(...)` forwarding in `nqNirCall`.

## Local Verification
- `bash scripts/bootstrap-native.sh`: **PASSED**
  - `stage4_sha256 == stage5_sha256 == 70a853293b9574f95cb9424889453a472e14bc94a5d75ceb950d83f46b780a11` (`1,642,320` bytes)
  - `shlite_sha256 == 45bbfc70a113f308ae1628caddb27854c1b74243ee4ccc700c64e7b12763fa44` (`1,097,200` bytes)
- `tests/shlite_conformance_test.sh`: **PASSED** (Peak RSS `9,472 KB`)
- `tests/p0_security_and_backend_test.sh`: **PASSED**
- `tests/nir_cross_backend_conformance.sh`: **PASSED**
- `tests/selfhost_rev_arm64_test.sh`: **PASSED**
- `tests/sira/sira_test.sh`: **PASSED**
- `tests/continuity/continuity_test.sh`: **PASSED**
- `build-selfhost-native/noqeri doctor .` and `build-werror/noqeri doctor .`: **PASSED**
