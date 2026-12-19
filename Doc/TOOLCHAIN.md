# Noqeri Toolchain & Compiler Pipeline (v0.1.5.7)

The Noqeri toolchain is unified under a single `noqeri` executable, paired with specialized runtime/daemon binaries (`noqeri-nqri`, `noqeri-web`, `noqeri-pkg`, `noqeri-mcp`, `noqeri-ai`).

## Compilation Pipeline

```text
  .noqeri source
       │
       ▼
  Lexer & Parser (AST)        ──► `noqeri lex`, `noqeri format`
       │
       ▼
  Module & Package Resolver   ──► `Lib/` stdlib + `project.nqon` / `noqeri.lock`
       │
       ▼
  Type Checker & Generics     ──► `noqeri check` (text / JSON / NQON)
       │
       ▼
  Leash Ownership & Safety    ──► `LexicalLoanChecker`, `SendSyncChecker`, `LeashVerifier`
       │
       ▼
  Typed NIR + Optimizer       ──► `noqeri nir` (-O0 .. -O3, -Os, -Oz)
       │
       ├──► Reference Interpreter (`noqeri run`, `noqeri test [--checked]`)
       ├──► LLVM AOT / Loom (`noqeri build`, `noqeri build-exe`, `noqeri link`)
       ├──► Portable C11 Compat (`noqeri emit-c`, `noqeri build-exe --backend=c`, `noqeri build-lib`)
       ├──► NQRI Bytecode VM (`noqeri nqri`, Stage-2/Stage-3 self-hosting)
       ├──► WebAssembly (`noqeri wasm`)
       ├──► WebGPU WGSL / Compute (`noqeri shader`, `noqeri compute-wgsl`)
       └──► Native Web (`noqeri web frontend|app|backend|compile|build-app`)
```

## Core Subsystems

| Subsystem | Role |
| --- | --- |
| **Etch** | Monomorphization and ISA-specialized generic symbol generation (`--isa=generic\|sse4.2\|avx2\|avx512\|neon`). |
| **Leash** | Compile-time non-lexical borrow checking, XOR aliasing, move/drop validation, and arena reset safety (`nq_leash_arena`). |
| **NIR** | Typed intermediate representation (`NirProgram`, `CheckNonNull`, `CheckBounds`, atomics, `CheckedIrEvaluator`). |
| **Loom** | Static linking and single-binary executable packaging (`--static`, `--thinlto`, `--libc=musl`). |
| **Swarm** | Multi-core parallel worker pool (`nq_compute_parallel_for`, `nq_swarm_dispatch`) and tiled GEMM compute runtime. |
| **Spark** | Pure float compute kernel lowering to WebGPU WGSL (`noqeri compute-wgsl`, `noqeri shader`). |
| **NQRI** | Portable bytecode format and VM (`noqeri-nqri`) used for cross-platform execution and reproducible self-hosting. |
| **Nodule (`.ndl`)** | Content-addressed, script-free package distribution format managed via `noqeri pkg`. |

See [Core Compiler & Runtime Subsystems](reference/subsystems.md) for full details on Leash, Loom, NIR, Etch, Swarm, and Spark.

## Project & Build Formats

- **Language Project Manifest:** `project.nqon` with deterministic lockfile `noqeri.lock` (see [Projects](PROJECTS.md) and [NQON](NQON.md)). Legacy `project.noqeri` is supported for migration only; new projects must use `project.nqon`.
- **Compiler Bootstrap Build:** CMake (`CMakeLists.txt`, `CMakePresets.json`) builds the C++17 hosted compiler (`noqeri`) and native runtime libraries, then executes Stage-1 -> Stage-2 -> Stage-3 NQRI self-hosting verification via `scripts/build.sh` (or `scripts/build.ps1` on Windows).

See [CLI Reference](using/cli.md) for all commands and flags, and [Platform Support](PLATFORM_SUPPORT.md) for target contracts.
