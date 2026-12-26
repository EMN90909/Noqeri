# Noqeri NIR Production Migration Inventory (v0.1.6)

- **Baseline Commit:** `99112bcb8c776971c4f764d5d86225ba41d9ac95`
- **Machine-Readable Inventory:** `build/reports/nir-migration-inventory.json` (`170` C/C++ files inventoried across `Compiler/`, `Include/noqeri/`, and `Runtime/native/`; `49` self-hosted `.noqeri` modules in `Compiler/selfhost/`).
- **SHLite Discovery Result:** Zero `SHLite` / `shlite` compiler source files or symbols existed on baseline `main` (`Changes.MD/02` and `Changes.MD/06` referenced `SH-Lite` only in historical prose). The provisional SHLite specification is documented separately in `Doc/SHLITE_ARCHITECTURE.md`.

---

## Core Compiler Module Mapping & Retirement Criteria

| C++ Module | Lines | Selfhost `.noqeri` Counterpart | Status | Priority | Retirement Gate |
| --- | ---: | --- | --- | --- | --- |
| `Compiler/bootstrap/lexer_host.cpp` | 22 | `Compiler/selfhost/lexer.noqeri` | Migrated | P0 | Default driver switches to Stage-4 native |
| `Compiler/bootstrap/parser_host.cpp` | 1055 | `parser.noqeri`, `parser_expr.noqeri`, `parser_stmt.noqeri` | Migrated (core syntax) | P0 | Full 1.5 grammar parity (`->`, `effect`, `f"..."`, lambdas) |
| `Compiler/nir.cpp` | 914 | `Compiler/selfhost/nir.noqeri` | Migrated | P0 | Canonical typed SSA NIR invariants + verifier parity |
| `Compiler/nqri_backend.cpp` | 545 | `Compiler/selfhost/nqri_writer.noqeri` | Migrated | P1 | Stage-1/2/3 parity verified |
| `Compiler/bootstrap/formatter_host.cpp` | 118 | `Compiler/selfhost/formatter.noqeri` | Migrated | P2 | `noqeri fmt` routed through Stage-4 |
| `Compiler/type_checker.cpp` | 1505 | `semantics.noqeri`, `semantic_program.noqeri`, `type_ref.noqeri` | Partial | P0 | Generic specialization, strict lexical `unsafe`, full inference |
| `Compiler/lifetime.cpp` & `safety.cpp` | 434 | `leash.noqeri`, `security.noqeri`, `semantic_program.noqeri` | Partial | P0 | Borrow/move/drop/escape/slice/deref compile-fail parity |
| `Compiler/optimizer.cpp` & `nir_analysis.cpp` | 3929 | `optimizer.noqeri`, `etch.noqeri` | Partial | P1 | Shared NIR pass manager, CFG/dominance/GVN/LICM/BCE/DCE |
| `Compiler/native_backend.cpp` & `register_alloc.cpp` | 3294 | `native_x64.noqeri`, `native_arm64.noqeri`, `elf_writer.noqeri` | Partial | P1 | Full SysV AMD64 & AAPCS64 ABI, regalloc spills, PIC/relocs |
| `Include/noqeri/direct_llvm.hpp` | 262 | `Compiler/selfhost/llvm_emitter.noqeri` | Partial | P0 | Full NIR opcode coverage, `clang`/`opt` validation, fail-closed errors |
| `Compiler/shader_backend.cpp` & `compute_ir.cpp` | 781 | `spark.noqeri`, `swarm.noqeri` | Partial | P2 | Validated WGSL emission + provably disjoint Swarm loops |
| `Compiler/modules.cpp` | 610 | `Compiler/selfhost/imports.noqeri` | Partial | P1 | Transitive import closure in `native_pipeline` / `selfhost_native_rt` |
| `Compiler/portable_c_backend.cpp` | 2748 | Compatibility fallback | C++-only | P2 | Retained as optional compatibility path until `.noqeri` C emitter passes C11 gate |
| `Compiler/wasm_backend.cpp` | 302 | Optional target | C++-only | P3 | Retained until `.noqeri` WASM32 emitter qualifies |
| `Runtime/native/nqri_vm*.inc` | 604 | Archival VM host | C++ bootstrap | P0 | Fix 50M step exhaustion on `optimizer.noqeri`; keep isolated for Stage-1..3 verification |
| `Runtime/native/rev_runtime.cpp` | 1608 | `rev.noqeri`, `selfhost_app_rt.c` | Partial | P1 | Full journal schema/crypto/concurrency/crash parity |
| `Runtime/native/mcp_server.cpp` | 376 | Native C++ stdio daemon | C++-only | P0 | Fix Windows `run_compiler_args` (`CreateProcessA`); plan `.noqeri` replacement |
| `Runtime/native/selfhost_native_rt.c` | 474 | Thin OS process/file/linker shim | Shim | P0 | Replace `system()` with `fork`/`execvp` (`argv`); shrink to minimal ABI shim |
| `Runtime/native/selfhost_app_rt.c` | 194 | Minimal startup / POSIX / REV shim | Shim | P1 | Migrate reusable logic into `Compiler/selfhost/runtime_rt.noqeri` / stdlib |

---

## Retirement Policy
1. Preserve C++ Stage-0 (`build/noqeri`, `noqeri-nqri`) as an isolated archival reference until every target gate passes natively.
2. Never delete C++ code before the corresponding `.noqeri` implementation passes unit, compile-fail, cross-backend differential, and Stage-4/5 bootstrap gates.
3. Minimal OS ABI shims (startup `_start`, `execvp` linker driver, POSIX `pthread`/libc/syscall wrappers) remain narrowly scoped in C without duplicating compiler semantics.
