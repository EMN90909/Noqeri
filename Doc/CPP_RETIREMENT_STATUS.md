# Noqeri C++ Compiler & Runtime Retirement Status (v0.1.6)

This document tracks the measured transition from the C++17 Stage-0 compiler and runtime libraries to the self-hosted Pure-Noqeri (`Compiler/selfhost/*.noqeri`) + NIR-native toolchain. It follows the component inventory recorded in [NIR_PRODUCTION_MIGRATION.md](NIR_PRODUCTION_MIGRATION.md) and [`nir-migration-inventory.json`](nir-migration-inventory.json).

## 1. Summary Policy
- **Primary Self-Hosted Path (`build-selfhost-native/noqeri-stage4-native`)**: Handles frontend lexing/parsing, semantic checking (default-safe lexical `unsafe`), Leash ownership/provenance checks, Etch NIR optimization passes, Loom CFG-aware concurrency verification, Swarm fail-closed loop planning, Spark WGSL lowering, REV static effect checks, x86-64 ELF64 native emission, AArch64 ELF64 emission, and NIR -> LLVM IR (`compile-llvm`) emission.
- **No Premature C++ Deletion**: Historical Stage-0 C++ (`Compiler/`, `build-werror/noqeri`) and native C/C++ runtimes remain intact as deterministic cross-check oracles and required host runtimes until every retirement gate below is satisfied on all target platforms.

## 2. Migration & Retirement Matrix

| Subsystem / Source | Pure-Noqeri Owner | Current Production Role | Retirement Gate Status | Remaining C++ / C Dependency |
|---|---|---|---|---|
| Lexer & Parser | `lexer.noqeri`, `parser.noqeri`, `parser_expr.noqeri`, `parser_stmt.noqeri` | Primary for selfhost ELF64 / ARM64 / LLVM IR / SHLite; Stage-2 NQRI syntax passes all 32 selfhost sources under 50M steps | **Oracle Retained** | `Compiler/bootstrap/{lexer,parser}_host.cpp` kept for C++ oracle (`--backend=llvm`, `emit-c`, `noqeri-nqri`) |
| Type Checker & Semantics | `semantics.noqeri`, `semantic_program.noqeri`, `type_ref.noqeri`, `record_layout.noqeri`, `generic_metadata.noqeri` | Default-safe (`unsafeAllowed=false`) matching C++ `--safe` (`-209`); `-205` cast parity | **Oracle Retained** | `Compiler/type_checker.cpp` retained for C++ IDE/LSP/formatter/oracle tests |
| NIR Core & Lowering | `nir.noqeri`, `lower.noqeri`, `pipeline.noqeri`, `native_pipeline.noqeri` | Canonical IR for x86-64, AArch64, LLVM emitter, SHLite | **Oracle Retained** | `Compiler/nir.cpp` / `Include/noqeri/nir.hpp` retained for C++ test targets & portable C11 emitter |
| NIR Optimizer & Etch | `optimizer.noqeri`, `etch.noqeri` | Shared pass pipeline + SSA dominance/def-redef bounds invalidation | **Active Primary (SH)** | `Compiler/optimizer.cpp` retained for C++ LLVM/C11 path |
| Native Backends (x86-64 / ARM64) | `native_x64.noqeri`, `native_arm64.noqeri` | Stage 4 == Stage 5 bit-for-bit reproducible x86-64 ELF64; ARM64 ELF64 verified via QEMU & C-ABI FFI | **Active Primary (Linux ELF64)** | `Compiler/native_backend.cpp` (`macho`/`coff` Windows/macOS object formats & ThinLTO oracle) |
| LLVM IR Backend | `llvm_emitter.noqeri` | Full NIR subset, effect/extern declarations, `len`/`slice`, `[T; N]` zero-init, `-962` fail-closed on `asm` | **Active Primary (SH LLVM)** | `Compiler/native_backend.cpp` LLVM API emitter kept for Windows/macOS & benchmark oracle |
| Portable C11 Backend | `c_emitter.noqeri` | `noqeri-stage4-native emit-c <src.noqeri> <out.c>` (verified C11 parity via `cc -std=c11`); `build-werror/noqeri emit-c` kept as oracle | **Active Primary (SH)** | `Compiler/portable_c_backend.cpp` retained for full-host scalar C11 portability gate |
| Memory Safety (Leash) | `leash.noqeri` | CFG ownership-state lattice merging (`MaybeMoved` state 5), stack-escape return checks (`-942`), fail-closed capacity (`-944`), provenance across NIR | **Active Primary (SH)** | `Compiler/safety.cpp` holds extra C++ host loan diagnostics for legacy `ctest` targets |
| Concurrency / Parallel / GPU (Loom, Swarm, Spark) | `loom.noqeri`, `swarm.noqeri`, `spark.noqeri` | Loom CFG + fail-closed worklist (`-930`), Swarm non-zero affine stride + loop bounds + aliasing proof, Spark WGSL compute emission | **Active Primary (SH)** | C++ host adapters in `Compiler/bootstrap/` and `Runtime/native/compute_runtime.*` |
| Deterministic Effects (REV) | `rev.noqeri` + NIR `nqNirEffectCall` | Pure-Noqeri FIPS 180-4 SHA-256, RFC 2104 HMAC-SHA256, RFC 8439 ChaCha20-Poly1305 AEAD, canonical `NQREV3` full-field hash chain (`effectId`+`payload`+`resultHash`) + legacy `NQREV2` rejection, embedded ring buffer | **Active Primary (SH)** | `Runtime/native/rev_runtime.cpp` retained for C++ `noqeri_rev` ctests & host CLI file-replay integration |
| Native CLI / Linker Driver | `main.noqeri` + `Runtime/native/selfhost_native_rt.c` | Argument-vector `fork`/`execvp` (`run_argv`, zero shell expansion), in-memory ELF/LLVM `main` scan, `emit-c`, `--profile=shlite`, `rev selftest`, `--unsafe`, `--debug` | **Thin C Shim (Intentional)** | `selfhost_native_rt.c` & `selfhost_app_rt.c` remain minimal POSIX/C shims |
| NQRI VM & MCP Server | `nqri_writer.noqeri` | VM execution & MCP stdio server | **C++ Runtime** | `Runtime/native/nqri_vm_part*.inc`, `Runtime/native/mcp_server.cpp` (POSIX + Win32 `CreateProcessA`) |
| SHLite Profile *(Provisional)* | `shlite.noqeri`, `shlite_main.noqeri`, `shlite-sources.txt` | Standalone smaller compiler binary (`build-selfhost-native/noqeri-shlite`) with compact workspace (`16384` AST / `32768` NIR) + `-970`/`-971` fail-closed | **Provisional Active** | Invoked via standalone `noqeri-shlite` or `--profile=shlite` |

## 3. Minimal Permitted Non-Noqeri Shims
Per [AGENTS.md](../AGENTS.md) and the pure-Noqeri migration contract, only minimal C / OS-ABI layers remain by design:
1. [selfhost_native_rt.c](../Runtime/native/selfhost_native_rt.c): CLI argument dispatch, safe `execvp` linker invocation, file I/O arena buffers.
2. [selfhost_app_rt.c](../Runtime/native/selfhost_app_rt.c): Zeroed arena allocator (`calloc`), `print`/`bounds_trap`, and Swarm `pthread` trampoline.
3. System libc / pthreads / libm / dynamic linker / OpenSSL (when TLS runtime tests link).

## 4. Remaining Blockers Before Physically Deleting `Compiler/*.cpp`
1. `CMakeLists.txt` and 30+ GitHub Actions workflows (`stage2-rebuild-candidate.yml`, `llvm-benchmark-gate.yml`, `web-benchmark.yml`, `rev.yml`, `noqeri doctor .`) still build/invoke `build/noqeri` or `noqeri-nqri` for Windows COFF / macOS Mach-O / NQRI Stage-1 parity.
2. Windows `noqeri-mcp-stdio` and NQRI VM (`Runtime/native/nqri_vm_part*.inc`) remain in C++ until migrated or retired with Stage-1 NQRI parity.
3. Full `emit-c` coverage for complex structs/externs in `c_emitter.noqeri` is still expanding relative to `Compiler/portable_c_backend.cpp`.
