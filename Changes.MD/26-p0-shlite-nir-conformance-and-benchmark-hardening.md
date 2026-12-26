# 26 — P0 Security/Budget Fixes, SHLite Profile, Cross-Backend Conformance & Selfhost Performance

## Summary of Changes

### 1. P0 Bug, Security, and CI Regressions Fixed
- **NQRI 50M Step-Budget Exhaustion (`Run 51855378567`)**:
  - `Runtime/native/nqri_vm_part4.inc`, `Runtime/native/nqri_vm_part5.inc`: Added instruction step counter and `NOQERI_NQRI_PROFILE=1` / `NOQERI_NQRI_STEP_BUDGET` instrumentation (preserving the default 50,000,000 budget).
  - `Compiler/selfhost/lexer.noqeri`, `Compiler/selfhost/parser_expr.noqeri`, `Compiler/selfhost/parser_stmt.noqeri`: Eliminated redundant hot-path calls and repeated token cloning so all 32 selfhost sources in `Compiler/selfhost/stage2-sources.txt` pass Stage-2 `syntax` check within the 50M budget.
- **Default-Safe Lexical `unsafe` Enforcement + Scalar `&x` Pointer Fix**:
  - `Compiler/selfhost/semantic_program.noqeri`, `Compiler/selfhost/native_pipeline.noqeri`: Changed native compiler default to `unsafeAllowed=false` (`-209` outside explicit `unsafe { ... }`; opt-in override via `--unsafe` / `compile-manifest` flag `+256`).
  - `Compiler/selfhost/native_x64.noqeri`: Restricted `varIsPtr` tracking on `PtrAdd` to entries with `ins.symbol != 0 as u64`, fixing scalar `&x` address load corruption (`let p: *int = &x; p[0] = *p + 7`).
- **LLVM IR Emitter Completeness & Fail-Closed Diagnostics (`Compiler/selfhost/llvm_emitter.noqeri`)**:
  - Emits external and `effect` `declare i64 @...` prototypes, handles `len()` / `slice()` intrinsics and `[T; N]` zero-initialized arena allocations, compacts IR header/helper emits within Stage-2 register limits, and fails closed (`-962`) on inline `asm` / unsupported NIR opcodes.
- **Injection-Free Linker Process Launch (`Runtime/native/selfhost_native_rt.c`)**:
  - Replaced `system()` calls with `fork()` + `execvp()` + `waitpid()` (`run_argv`), added in-memory ELF64 / LLVM IR `main` symbol scanning, and added `--unsafe`, `--debug`/`-O0`, `--profile=shlite`, `shlite`, and `argv[0] == "noqeri-shlite"` dispatch.
- **Windows `noqeri-mcp-stdio` Regression (`Run 51854027289`)**:
  - `Runtime/native/mcp_server.cpp`: Implemented Win32 `CreatePipe` / `CreateProcessA` execution path returning `{"exit_code":...,"output":...}` instead of the legacy stub.

### 2. Provisional SHLite Profile & Subsystem Hardening
- `Compiler/selfhost/shlite.noqeri`, `Doc/SHLITE_ARCHITECTURE.md`: Defined provisional SHLite AST/NIR subset verifier (`-970` / `-971` fail-closed) sharing canonical parser/semantics/Etch/native-x64 pipeline (`debugMode=false`, `optimize=true`) and added `noqeri-shlite` symlink in `scripts/bootstrap-native.sh`.
- `Compiler/selfhost/etch.noqeri`: Invalidates constant and bounds-proof caches when a register is redefined within a basic block.
- `Compiler/selfhost/loom.noqeri`: Replaced flat lock/spawn counters with CFG branch/jump/return balance verification (`-933` / `-934`).
- `Compiler/selfhost/swarm.noqeri`: Fail-closed dependence checks (`kernels=0`) on external calls, atomics, volatile memory, multiple writes, or non-`PtrAdd` stores.

### 3. x86-64 Codegen & Benchmarks
- `Compiler/selfhost/native_x64.noqeri`: Added `nqX64EmitLoadMem64Reg` and `nqX64ReservePoolHw` (deduplicated with `nqX64StoreSsaDest`) so SIB (`arr[i]`) and 64-bit pointer loads target pooled registers directly without redundant `%rax` moves, and ensured `raxReg` is invalidated whenever `PtrAdd` clobbers `%rax` via `baseHw == 0`.
- `benchmarks/suite/rebuild_and_benchmark.py`: Added `Noqeri (SH LLVM)` and `Noqeri (SH Lite)` benchmark targets.

### 4. Qualification, Inventory & Conformance CI
- Added machine-readable & human migration inventory (`build/reports/nir-migration-inventory.json`, `Doc/NIR_PRODUCTION_MIGRATION.md`, `Doc/CPP_RETIREMENT_STATUS.md`, `Doc/NIR_PRODUCTION_QUALIFICATION.md`).
- Added `tests/p0_security_and_backend_test.sh`, `tests/nir_cross_backend_conformance.sh`, and `.github/workflows/nir-backend-conformance.yml`.
- Updated `Compiler/selfhost/trusted-stage2-native.o` and `Compiler/selfhost/trusted-stage2-native.sha256` to `df0c6db6b78d37379aea3548e144e609d76e87535d8566759a650c3e69c6f92b` (Stage-4 == Stage-5 verified).
