# Noqeri Native NIR Production Qualification Evidence (v0.1.6)

This document records the concrete security, correctness, cross-backend conformance, and reproducibility qualification gates established for the self-hosted Pure-Noqeri NIR compiler (`Compiler/selfhost/`) and the provisional SHLite profile (`Compiler/selfhost/shlite.noqeri`).

## 1. Reproducible Self-Hosting & Zero-GC Verification
- **Command**: `bash scripts/bootstrap-native.sh` and `./scripts/verify_no_gc_symbols.sh build-selfhost-native/noqeri-stage4-native`
- **Mechanism**:
  - Verifies pinned `Compiler/selfhost/trusted-stage2-native.sha256` against `Compiler/selfhost/trusted-stage2-native.o`.
  - Links Stage-2, compiles Stage-3 ELF64 object, links Stage-3, compiles Stage-4 ELF64 object, links `noqeri-stage4-native` (and `noqeri-shlite` symlink), compiles Stage-5 ELF64 object, links `noqeri-stage5-native`.
  - Requires byte-for-byte identity (`cmp -s`) across both Stage-4 vs Stage-5 objects and linked executables.
  - Runs `validation.noqeri` (exit `42`), `--selftest`, `check`, `rev verify`, `swarm`, `compile-llvm`, and `compute-wgsl`.
  - Verifies zero garbage-collector or refcounting symbols in the self-hosted binary (`verify_no_gc_symbols.sh`).

## 2. P0 Security, Budget & Regression Gates
Test suite: [p0_security_and_backend_test.sh](file:///home/antigravity/EMN90909/Noqeri/tests/p0_security_and_backend_test.sh)

1. **NQRI Stage-2 50M Step Budget (`Run 51855378567`)**:
   - Deterministic profiling (`NOQERI_NQRI_PROFILE=1` in [nqri_vm_part4.inc](file:///home/antigravity/EMN90909/Noqeri/Runtime/native/nqri_vm_part4.inc)) plus lexer/parser hot-path reductions ([lexer.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/lexer.noqeri), [parser_expr.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/parser_expr.noqeri), [parser_stmt.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/parser_stmt.noqeri)) keep all 32 compiler files in `stage2-sources.txt` within the default 50,000,000 step budget (highest measured: `optimizer.noqeri` ~29.7M steps).
2. **Lexical `unsafe` Enforcement & Pointer Semantics**:
   - Default compilation (`unsafeAllowed = false`) rejects raw dereference, pointer indexing, pointer casts, and raw pointer `slice(ptr, len)` outside explicit `unsafe { ... }` with status `-209`, matching `./build-werror/noqeri check --safe`.
   - Fixed scalar `&x` pointer misinference in [native_x64.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/native_x64.noqeri) (`PtrAdd(Addr(x), 0)` where `ins.symbol != 0`), verified by executing `let p: *int = &x; p[0] = *p + 7` returning `42`.
3. **Self-Hosted LLVM IR Completeness & Fail-Closed Diagnostics**:
   - [llvm_emitter.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/llvm_emitter.noqeri) emits verified LLVM IR (`clang -x ir -fsyntax-only` + `clang -O2` execution) with external/effect `declare` prototypes, `len()`/`slice()` lowering, `[T; N]` zero-initialized arena allocations, and fail-closed `-962` rejection on inline `asm` / unsupported NIR opcodes.
4. **Command-Injection-Free Linker Driver**:
   - [selfhost_native_rt.c](file:///home/antigravity/EMN90909/Noqeri/Runtime/native/selfhost_native_rt.c) launches `gcc`/`clang`/`aarch64-linux-gnu-gcc` exclusively via `fork()` + `execvp()` (`run_argv`), verified against paths containing spaces, quotes, `$()`, backticks, semicolons, and UTF-8 characters.
5. **Windows `noqeri-mcp-stdio` Regression (`Run 51854027289`)**:
   - [mcp_server.cpp](file:///home/antigravity/EMN90909/Noqeri/Runtime/native/mcp_server.cpp) implements Windows `CreatePipe`/`CreateProcessA` process execution returning structured `{"exit_code":...,"output":...}` JSON.
6. **Provisional SHLite Profile**:
   - [shlite.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/shlite.noqeri) validates canonical Noqeri subset syntax and NIR opcodes (`-970` / `-971` fail-closed), executes shared optimizer + x86-64 native codegen, and passes conformance tests via `noqeri-shlite`.

## 3. 7-Target Differential & Subsystem Conformance
Test suites: [nir_cross_backend_conformance.sh](file:///home/antigravity/EMN90909/Noqeri/tests/nir_cross_backend_conformance.sh) and [selfhost_rev_arm64_test.sh](file:///home/antigravity/EMN90909/Noqeri/tests/selfhost_rev_arm64_test.sh)

- **7-Target Output Parity (`diff_core.noqeri` -> `291`)**: Selfhost NIR x86-64, Selfhost NIR -> LLVM IR (`clang`), Provisional SHLite, Selfhost ARM64 ELF64 (`qemu-aarch64`), C++ `--backend=llvm`, C++ Portable C11 (`emit-c` + `cc`), and NQRI VM (`run`).
- **Etch Soundness Regression**: [etch.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/etch.noqeri) invalidates `checkedReg`/`checkedBound` and constant tracking on register/variable redefinition; reassigned out-of-bounds index traps as required on both x86-64 and LLVM.
- **Loom CFG Verification**: [loom.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/loom.noqeri) verifies balanced early-return lock states and rejects leaked locks (`-933`) and branch-merge lock mismatches (`-934`).
- **Swarm Fail-Closed Dependence Analysis**: [swarm.noqeri](file:///home/antigravity/EMN90909/Noqeri/Compiler/selfhost/swarm.noqeri) refuses parallelization (`kernels=0`) for loops containing external calls, atomics, volatile memory, multiple writes, or non-`PtrAdd` stores.
- **C-ABI FFI & REV/ARM64 Qualification**: Verified real C-object linking (`68`) on both x86-64 and AArch64 QEMU, plus static REV effect rejection (`-209`), REV effect ordering barriers (`30`), and AArch64 bounds/modulo execution.
- **CI Integration**: Automated on every PR/push via [nir-backend-conformance.yml](file:///home/antigravity/EMN90909/Noqeri/.github/workflows/nir-backend-conformance.yml).
