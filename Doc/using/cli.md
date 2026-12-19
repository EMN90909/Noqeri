# Command-Line Reference (`noqeri` v0.1.5.7)

The `noqeri` CLI is the single entry point for checking, formatting, running, testing, compiling, packaging, and serving Noqeri code.

## Core Development Commands

| Command | Description |
| --- | --- |
| `noqeri --version` / `version` | Print compiler, language, edition, ABI, and target versions. |
| `noqeri new <name> [dir] [--web]` | Create a new project (`project.nqon`, `noqeri.lock`, `src/main.noqeri`, `tests/`). |
| `noqeri gen <resource\|model\|route\|migration> <Name> [field:type ...]` | Scaffold web application artifacts. |
| `noqeri check [file] [-O...] [--json\|--format=json\|nqon]` | Type-check and run Leash borrow checks; emit text, JSON, or NQON diagnostics. |
| `noqeri explain <CODE> [--format=json\|nqon]` | Explain a diagnostic rule (e.g. `NQR-L5402`), its cause, and suggested fix. |
| `noqeri format <file> [--style=compact\|readable\|preserve] [--check]` | Format `.noqeri` source or verify formatting in CI. |
| `noqeri lex <file>` | Print lexer token stream for debugging. |
| `noqeri nir [file] [-O...]` | Lower module graph to typed NIR and print IR. |
| `noqeri run [file] [-O...]` | Execute via the reference interpreter. |
| `noqeri test [dir] [--checked]` | Recursively compile and run `.noqeri` tests (`--checked` enables extra runtime borrow/allocation checks). |
| `noqeri lsp` | Run the JSON-RPC Language Server over stdio. |

## Native, Portable C, WASM & NQRI Compilation

| Command | Description |
| --- | --- |
| `noqeri build [file] [out.s] [-O...]` | Emit target assembly (add `--remote` for Build cloud compilation). |
| `noqeri build-exe [file] [output] [-O...]` | Compile a standalone host executable (defaults to static Loom linking). |
| `noqeri build-lib [file] [lib.so\|a] [-O...]` | Compile a native shared or static library via C. |
| `noqeri emit-c [file] [out.c] [-O...]` | Emit checked portable C11 source. |
| `noqeri nqri [file] [module.nqri]` | Emit portable NQRI bytecode module. |
| `noqeri wasm [file] [module.wasm]` | Emit direct scalar NIR-to-WASM module. |
| `noqeri assemble <asm> <object> [target]` | Run the assembler adapter directly without a shell. |
| `noqeri link <output> <object...>` | Link objects (`--static` for Loom single-binary output). |
| `noqeri bindgen <header.h\|hpp\|zig> [-o out.noqeri]` | Generate Noqeri FFI bindings from C/C++/Zig headers. |

### Optimization, Backend & Safety Flags

- **Optimization:** `-O0`, `-O1`, `-O2`, `-O3`, `-Os`, `-Oz`, `--dev` (`-O0`), `--release` (`-O3 --thinlto`)
- **Backend & ISA:** `--backend=llvm|c`, `--isa=generic|sse4.2|avx2|avx512|neon`, `--thinlto`, `--time-passes`
- **Target & Linking:** `--target <triple|native>`, `--static`, `--dynamic`, `--freestanding`, `--visibility=hidden`, `--linker-script=<path>`, `--map=<path>`, `--libc=<musl|glibc>`, `--embed=<file>`
- **Safety:** `--safe` (require explicit `unsafe` blocks), `--unsafe` (legacy trusted mode)

## Packages, Verification & Diagnostics

| Command | Description |
| --- | --- |
| `noqeri manifest [file]` | Read and validate `project.nqon`. |
| `noqeri lock [file]` | Generate content-addressed `noqeri.lock`. |
| `noqeri pkg pack\|publish\|add\|install\|resolve\|vendor\|audit ...` | Manage `.ndl` packages and registry dependencies. |
| `noqeri audit [dir]` | Verify lockfile integrity and review capability permissions. |
| `noqeri doctor [dir]` / `release-check [dir]` | Validate repository health and release readiness. |
| `noqeri targets` / `toolchain` | List target contracts and Etch/Leash/Loom/LLVM capabilities. |

## Web, GPU, Database, AI & MCP

| Command | Description |
| --- | --- |
| `noqeri web frontend <app> <out>` / `web build` | Emit JS-free static HTML/CSS routes. |
| `noqeri web app <file.noqeri> [port]` / `web backend` | Run the one-file full-stack native server (`NOQERI_WEB_HOST`, `PORT`). |
| `noqeri web compile <app-dir> <binary>` | Compile a JS-free full-stack native executable. |
| `noqeri web build-app <app> <out>` | Emit an application frontend bundle (`noqeri-application.json`). |
| `noqeri shader [file] [out.wgsl] --stage=compute\|fragment\|vertex` | Emit WebGPU WGSL shaders. |
| `noqeri compute-wgsl` / `compute-run` | Lift pure float kernels to Spark f32 WGSL or execute reference f64 kernels. |
| `noqeri sql <cmd>` / `db <script.nqd>` | Invoke NoeSQL (`NOESQL_BIN`) or legacy NoqeriDB. |
| `noqeri ai train\|predict\|agent\|lm\|transformer ...` | Offline CPU numerical/LM/transformer research tools. |
| `noqeri mcp [start\|live\|--login\|status\|kill]` | Manage the compiler-aware MCP server. |
