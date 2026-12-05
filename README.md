<p align="center">
  <img src="Brand/noqeri-emblem.svg" width="210" alt="Noqeri gold and silver emblem">
</p>

<h1 align="center">Noqeri</h1>

<p align="center">
  <strong>A general-purpose language with simple syntax and explicit systems control.</strong><br>
  Statically typed. C++-bootstrapped. Growing toward a Noqeri-owned compiler.
</p>

<p align="center">
  <a href="https://github.com/EMN90909/Noqeri/blob/main/CHANGELOG.md"><img alt="Version 0.1.5.5 developer preview" src="https://img.shields.io/badge/version-0.1.5.5%20preview-F59E0B"></a>
  <a href="LICENSE"><img alt="MIT or Apache-2.0" src="https://img.shields.io/badge/license-MIT%20OR%20Apache--2.0-2563EB"></a>
  <a href="Doc/PRODUCTION_READINESS.md"><img alt="Experimental development" src="https://img.shields.io/badge/readiness-experimental-64748B"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> ·
  <a href="#what-works-today">Capabilities</a> ·
  <a href="#toolchain-and-self-hosting">Toolchain</a> ·
  <a href="#benchmarks">Benchmarks</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="#project-status">Project status</a>
</p>

---

Noqeri is an evolving **statically typed, general-purpose programming language** developed by [Noethric](https://noethric.xyz). It combines inferred local variables and a compact application-oriented syntax with lower-level capabilities such as fixed-width integers, pointers, slices, atomics, native interfaces and explicit compiler targets.

This repository contains the working **C++17 Stage-0 compiler**, Noqeri-written compiler modules, the NQRI virtual machine, libraries, test infrastructure and experimental browser, graphics and distributed-computing subsystems. Their maturity is not uniform. **The current source version is `0.1.5.5`, an experimental developer preview, not a production-qualified release.** It is available under **MIT OR Apache-2.0**; see [licensing](LICENSES.md).

## AI Framework (experimental add-on)

The optional `noqeri/ai-framework@0.1.4` source package in
[noqeri-registry](https://github.com/EMN90909/noqeri-registry)
provides pure Noqeri training and agent-policy helpers. The main repository's
Apache-2.0 C++17 SDK adds reverse-mode tensor differentiation, a trainable
single-layer causal transformer, deterministic BPE tokenization and
scalar/tiled/SSE2 CPU backends. The source package **does not automatically
load the native SDK**. This remains an experimental research framework,
not a production LLM training system. See [framework guide](Doc/AI_FRAMEWORK.md).

```sh
noqeri ai transformer train corpus.txt scratch.nqtf --steps 200
noqeri ai transformer generate scratch.nqtf "Hello" --tokens 24
```

## Lightweight numerical and language-model research add-on (post-tag)

Noqeri remains a **general-purpose language**. Its opt-in Apache-2.0 CPU
numerical library exposes matrix multiplication, softmax, normalization and
causal attention, while the `noqeri ai lm` command trains and generates from
a tiny neural character model for learning and prototyping. This is **not yet**
a full transformer-based LLM training or serving ecosystem.

```sh
noqeri ai lm train corpus.txt model.nqlm --steps 2000
noqeri ai lm generate model.nqlm "Example" --tokens 32
```

The optional AI/ML framework now supports batched **AdamW**,
global-norm clipping, warmup/cosine schedules, holdout perplexity,
**restartable training checkpoints**, 1–4 causal-attention blocks, and
FP16/FP32 compute (FP64 master weights). An explicitly selected OpenCL
backend implements GPU-assisted FP32 matrix operations on physical GPU devices.
The physical GPU verification workflow requires a separately provisioned GPU
runner; CPU CI is not GPU execution evidence. Noqeri remains a
**general-purpose programming language** with unchanged grammar.

```sh
noqeri ai transformer train corpus.txt tuned.nqtf --optimizer adamw --batch 4 --steps 200 --rate 0.003 --validation 0.1
noqeri ai transformer evaluate tuned.nqtf corpus.txt
```

See [AI training and native integration](Doc/AI_FRAMEWORK.md) and
[advanced matrix API](Doc/AI_MATRIX_ADVANCED.md). The trainer is still a
bounded single-head research implementation rather than full LLM pretraining.

See [AI and language-model patch guide](Doc/AI_PATCH_V0_1_4.md). Post-tag
binary add-ons are shipped separately from the immutable v0.1.4 original.

## Native web app preview (v0.1.4)

Use the **single Noqeri CLI** for native static sites, JS-free full-stack
applications and database-driver discovery. `noqeri web <file.noqeri>`
continues to emit a browser ES module for backward compatibility.

```sh
noqeri web compile examples/native_web_fullstack ./my-noqeri-app
noqeri web build examples/native_web_static ./my-static-site
noqeri web drivers
```


```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target noqeri-web
./build/noqeri-web compile examples/native_web_fullstack ./my-noqeri-app
./my-noqeri-app 8080
```

The bundled app uses a C++17 bootstrap renderer, not typed-NIR web code generation. Shared layouts, dynamic route parameters, HTML-native validated actions, optional Basic authentication and bounded concurrent ingress are preview features. WebSocket framing is tested, but full WebSocket handshake/transport, production TLS/authz, and transactional multi-engine NoeSQL integration remain unqualified.

## A first look

Start with the basics:

```noqeri
let name = "Noqeri"

print("Hello from Noqeri!")
print(10 + 20)
```

That's it: create a value with `let`, then use `print()` to show something. No function declarations or extra conditions needed for your first program.

Local values can infer their types, semicolons are optional, and `if` / `while` conditions do not require parentheses. Functions, fixed-size arrays, slices, records, generics and imports are part of the language surface. See the [language reference](Doc/LANGUAGE_REFERENCE.md) and the checked-in [hello-world example](examples/hello.noqeri).

## Noqeri SDK downloads

New distribution releases package a **complete Noqeri SDK** rather than standalone compiler downloads. Each host-specific SDK includes the native `noqeri` compiler/CLI, NQRI VM/runtime, Noqeri standard library sources, package manager, and project build tools. See [Noqeri SDK installation and usage](Doc/SDK.md).

The SDK includes native `noqeri-pkg` for registry operations without Node.js. Online HTTPS requires an SDK build with libcurl; unsupported builds fail explicitly. `noqeri build-exe` uses the unified LLVM AOT/Loom pipeline by default; `--backend=c` remains a separately qualified compatibility path using a host C compiler.

The distribution matrix targets 16 configurations across Linux, Windows, macOS, Android/Termux, FreeBSD and OpenBSD. Build availability is not proof of successful execution on every target. The companion Android debug editor APK is separate from the CLI SDK. Past v0.1.4 assets retain their original names and contents; the new naming applies to newly built previews.

[Release packaging workflow](https://github.com/EMN90909/Noqeri/actions/workflows/distribution.yml) ·
[GitHub releases](https://github.com/EMN90909/Noqeri/releases) ·
[SDK and platform guide](Doc/DISTRIBUTION.md)
 · [Native toolchain contract](Doc/TOOLCHAIN_PRODUCTION.md)

## Quick start

**Prerequisites:** Git, CMake **3.16+**, and a **C++17 compiler**. The following configuration builds the real Stage-0 `noqeri` CLI while omitting optional mailbox/PGAS services and their platform-specific dependencies.

**Linux / macOS**

```sh
git clone https://github.com/EMN90909/Noqeri.git
cd Noqeri

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DNOQERI_GRAPHICS_PORTABLE_BUILD=ON
cmake --build build --config Release --target noqeri

./build/noqeri --version
./build/noqeri check examples/hello.noqeri
./build/noqeri run examples/hello.noqeri
```

**Windows (PowerShell, Visual Studio multi-config generator)**

```powershell
git clone https://github.com/EMN90909/Noqeri.git
cd Noqeri

cmake -S . -B build -DNOQERI_GRAPHICS_PORTABLE_BUILD=ON
cmake --build build --config Release --target noqeri

.\build\Release\noqeri.exe --version
.\build\Release\noqeri.exe check examples\hello.noqeri
.\build\Release\noqeri.exe run examples\hello.noqeri
```

For single-configuration generators, the executable is generally at `build/noqeri` (or `build/noqeri.exe`), rather than under `Release/`. This is a **source build**, not an installer or a signed binary release. The full default CMake configuration additionally builds experimental native components and, on Linux, requires **OpenSSL development libraries**. See [platform support](Doc/PLATFORM_SUPPORT.md) and [graphics build profiles](Doc/GRAPHICS_PLATFORM_SUPPORT.md).

### Try a project

```sh
./build/noqeri new demo
./build/noqeri check demo/src/main.noqeri
```

New projects use `project.nqon`, the portable **Noqeri Object Notation** manifest, rather than JSON or a JavaScript package manifest. For example:

```nqon
name = demo
version = "0.1.0"
```

NQON is a separate text data format, **not** the compiled bytecode format. Read [NQON's specification](Doc/NQON.md), [NQONL streaming records](Doc/NQONL.md), the [NQNX binary layout](Doc/NQNX.md), or [Getting started](Doc/GETTING_STARTED.md). The local [§11 benchmark gate](Doc/BENCHMARK_GATE.md) performs the required five-run median check without GitHub Actions.

## Web, database, WebSocket and AI hardening

The [October 2026 framework hardening matrix](Doc/FRAMEWORK_HARDENING_2026_10.md)
documents improved session expiry, concurrent rendering, TLS reverse-proxy
origin validation, typed SQL results, fragmented WebSocket message reassembly,
native tensor update safety, and real-browser security regression tests.
These are **developer-preview enhancements**, not evidence that production
TLS/authz, full typed-NIR web compilation, canonical NoeSQL ACID conformance
or complete WebSocket transport in the native preview server have been
delivered. The portable C ABI now has a separately tested HTTP/WebSocket
socket bridge for standalone native applications.

## What works today

The table describes **code present in this repository**, not a guarantee of production or cross-platform certification.

| Area | Current implementation | Important boundary |
| :--- | :--- | :--- |
| **Language** | Static checking, inferred locals, functions, records, generics, arrays/slices, imports and low-level systems features | Some Stage-2 parity and release conformance gates remain open |
| **Stage-0 compiler** | C++17 frontend, typed NIR, Leash ownership/alias checks, Etch monomorphization, optimization levels and unified LLVM AOT/Loom linking | LLVM, linker, libc and cross-target prerequisites still require platform qualification |
| **NQRI bootstrap** | SHA-256-pinned Stage-1 seed; Stage-2/Stage-3 bytecode rebuild and byte-equality check through a C++ NQRI VM | **Not** native self-hosting or independent seed attestation |
| **Web development** | Experimental Noqeri views, components, reactivity and a restricted web-to-ES-module compiler | Browser runtime and host tooling still use JavaScript; no production SSR/hydration |
| **Graphics & shaders** | Noqeri-authored CPU raster modules, portable framebuffer fastpaths, and limited vertex/fragment/compute shaders compiled to WGSL | Stage-0 C++ shader backend; GPU drivers and full 3D engine are not qualified |
| **Packages & data** | Package/lockfile tooling, portable NQON, Registry API experiments and NoeSQL adapters | Canonical NoeSQL and Registry integration is not end-to-end production-verified |
| **Distributed computing** | Experimental TLS, WAL, bounded remote bytecode execution and optional Linux RDMA provider | Native distributed-address lowering, hardware tests and automatic safe failover remain incomplete |

### Agent-friendly diagnostics and development loop

The Stage-0 compiler now supports source-highlighted, beginner-friendly errors
and `noqeri check src/main.noqeri --json` for structured feedback. An optional
offline, bounded JSON-lines agent host can read/edit Noqeri source, re-check,
emit bytecode or assembly, and stage the resulting artifact. It does not
automatically execute untrusted code or deploy to a remote environment.

See [Agent development loop](Doc/AGENT_DEVELOPMENT_LOOP.md).

### Everyday syntax (experimental compiler preview)

The bootstrap compiler now supports typed expression-body functions and
array/slice iteration, alongside the existing counted `repeat`:

```noqeri
function double(x: int): int = x * 2
let values = [1, 2, 3]
for item in values {
    print(double(item))
}
```

For numeric collections `Lib/std/numeric.noqeri` supplies `sum`,
`sum_checked`, `average_or`, `count_at_least`, `filter_at_least`,
and `map_add`. `Lib/std/file.noqeri` has caller-buffer `readText` and
`writeText` wrappers with status returns. There is no implicit dynamic
typing, growable-list literal, string interpolation, `?.`, `??`, lambda
filtering, or `?` propagation yet.

Stage-2 parser/semantic/lowering source has been updated, but its
**native-code self-hosting remains unqualified**; the [Stage-2 NQRI bytecode and execution checks passed](https://github.com/EMN90909/Noqeri/actions/runs/40371256165) after resolving
[Stage-2 reference-interpreter corruption #115](https://github.com/EMN90909/Noqeri/issues/115).
The Stage-0 examples and static Stage-2 source checks pass CI.
See [everyday syntax implementation and status](Doc/EVERYDAY_SYNTAX.md).

### Beginner functions, imports, collections and errors

[Beginner language and API conventions](Doc/BEGINNER_LANGUAGE_APIS.md) define
private single-return inference, canonical quoted `import "std/list"` /
`import "noqeri/ui" as ui`, consistent bounded collection helpers and
machine-readable, actionable compiler diagnostics. These are Stage-0/framework
incremental capabilities, not complete Stage-2 or growable collection parity.

### Useful compiler commands

These commands belong to the **Stage-0 `noqeri` executable** built above, not to the restricted self-hosted Stage-2 CLI.

| Command | What it does |
| :--- | :--- |
| `noqeri check file.noqeri` | Parse and type-check a source/module graph |
| `noqeri run file.noqeri` | Run through the reference execution path |
| `noqeri build file.noqeri output.s -O3` | Emit target assembly; **not** automatically a platform executable |
| `noqeri nqri file.noqeri module.nqri` | Emit portable NQRI bytecode |
| `noqeri new demo` | Create a starter project |
| `noqeri format file.noqeri` | Format source in place |
| `noqeri test tests` | Run the language test command against a directory |
| `noqeri shader file.noqeri output.wgsl --stage=fragment` | Compile the supported shader subset to WebGPU WGSL |

Other Stage-0 commands include `lex`, `nir`, `web`, `targets`, `manifest`, `lock`, `audit`, `doctor`, `lsp` and explicit assembler/linker adapters. Run `noqeri` without arguments to display the usage guide. The exact interfaces and supported feature sets are still evolving.

## Experimental web and graphics

<details>
<summary><strong>Browser UI built from Noqeri</strong></summary>

The checked-in web-view example uses `view` blocks, reactive events, local UI components and a small browser DOM runtime. Build it with **Node.js 22+**:

```sh
node Runtime/web-project.mjs examples/web_view dist-web
node --test tests/web-views.test.mjs tests/web-project.test.mjs tests/web-compiler.test.mjs
```

The builder generates HTML and ES modules; it does **not** turn the browser into a JavaScript-free runtime. See [Web Views](Doc/WEB_VIEWS_V1.md) · [Motion](Doc/WEB_MOTION.md), [the example](examples/web_view/main.noqeri), and [web implementation status](Doc/WEB_PROJECT_STATUS.md).

</details>

<details>
<summary><strong>CPU rendering and WebGPU shaders</strong></summary>

`Lib/std/render2d.noqeri` and `Lib/std/render3d.noqeri` contain CPU raster routines with separate native verification fixtures. The optional SDL2 bridge presents rendered frames. The Stage-0 shader backend converts a **restricted** Noqeri shader profile to WGSL:

```sh
./build/noqeri shader examples/shaders/vector_fragment.noqeri build/vector_fragment.wgsl --stage=fragment
```

WGSL compilation does not establish physical GPU compatibility. Browser WebGPU demonstrations also use JavaScript for device and resource setup. Read [shader profile v3](Doc/GPU_SHADER_V3.md), [3D qualification](Doc/RENDER3D_QUALIFICATION.md), and [the platform matrix](Doc/GRAPHICS_PLATFORM_SUPPORT.md).

</details>

<details>
<summary><strong>PGAS and native runtime experiments</strong></summary>

The repository includes experimental partition annotations, transport/security primitives, WAL-backed state, remote bytecode and an optional `libibverbs` backend. The compiler **rejects executing** partitioned programs through unsupported lowering paths rather than silently treating them as distributed. See [PGAS acceptance](Doc/PGAS_DISTRIBUTED_ACCEPTANCE.md) and [network qualification](Doc/PGAS_NETWORK_QUALIFICATION.md).

</details>

## Toolchain and self-hosting

```text
.noqeri source
    │
    ├── C++17 Stage-0 frontend → typed NIR → reference run / assembly / NQRI
    │
    ├── experimental web compiler → browser ES modules
    └── experimental shader backend → WGSL

Compiler/selfhost/*.noqeri
    └── pinned Stage-1 NQRI → C++ NQRI VM
          └── Stage-2 NQRI → Stage-3 NQRI (byte-equality verification)
```

There are **two different build paths**:

1. **`cmake --build build --target noqeri`** builds today's runnable **C++ Stage-0 CLI**.
2. **`./bootstrap.sh`** (or `.\bootstrap.ps1` on Windows) verifies the **pinned NQRI self-rebuild**. It builds or locates the VM, verifies the Stage-1 SHA-256 pin and compares Stage-2 and Stage-3 bytecode. It does **not** replace the Stage-0 CLI with a proven native self-hosted compiler.

The historical Stage-1 seed predates the `0.1.3` version alignment; its pinned provenance is not the version of the currently shipped CLI. Noqeri's object-format modules and native-code self-hosting work still require validation. See [bootstrap ownership](Compiler/selfhost/BOOTSTRAP.md), [self-hosting model](Doc/SELF_HOSTING.md) and [native targets](Doc/NATIVE_TARGETS.md).

## Repository layout

```text
Compiler/       Stage-0 implementation and Noqeri self-hosted compiler sources
Runtime/        NQRI VM, host adapters, browser tooling and runtime experiments
Lib/            Noqeri standard and optional game/security libraries
Include/        Compiler, runtime and embedding interfaces
Grammar/        Language grammar
examples/       Language, web, rendering and shader examples
Doc/            Specifications, qualification status and guides
tests/          Compiler, conformance, platform and integration tests
scripts/        Build and verification tools
Brand/          Project artwork
```

**File formats and extensions**

Noqeri uses a small family of formats for source code, structured data and machine-learning workflows:

| Extension | Format | Purpose |
| :--- | :--- | :--- |
| `.noqeri` | Noqeri source | Human-written programs and library modules. |
| `.nqri` | NQRI bytecode | Portable compiled instructions for the Noqeri runtime. |
| `.nqon` | **NQON · Noqeri Object Notation** | Structured objects and project/configuration data in a Noqeri-oriented notation. |
| `.nqonl` | **NQONL · Noqeri Object Notation Lines** | A line-oriented stream of NQON records, suited to sequential processing and event/data pipelines. |
| `.nqnx` | **NQNX · Noqeri Neural eXchange** | A model and tensor exchange format for moving machine-learning models between Noqeri tools and compatible workflows, serving a role in the same space as ONNX. |
| `.nqsv` | **NQSV · Noqeri Separated Values** | A tabular data format for rows and fields, intended for datasets and data exchange in CSV-style workflows. |

These formats have distinct roles: NQON handles structured objects, NQONL handles streams of those records, NQNX targets model exchange, and NQSV targets tabular data. See the [NQON specification](Doc/NQON.md), [NQONL specification](Doc/NQONL.md), and [NQNX format documentation](Doc/NQNX.md).

## Testing and release evidence

For the compiler-focused portable build:

```sh
ctest --test-dir build -C Release --output-on-failure
```

The full build has additional native test targets and prerequisites. To run the larger release gate, use Node.js and a complete checkout:

```sh
node scripts/qualify-release.mjs
```

**A failing release gate is meaningful.** It can identify unavailable suites, missing external qualifications or native self-hosting gaps; a passing unit test alone is not evidence of a stable release.

## Benchmarks

Reproduced locally with [`benchmarks/suite/rebuild_and_benchmark.sh`](benchmarks/suite/rebuild_and_benchmark.sh) (`Noqeri 0.1.5.5`, 1 compile warmup + 3 timed builds; 2 runtime warmups + 5 timed runs; kernel `ru_maxrss` via `vfork`+`wait4` in [`harness_rss.c`](benchmarks/suite/harness_rss.c); deterministic output checksum verified on every run). `Noqeri (LLVM AOT)` compiles via `--backend=llvm -O3 --isa=avx2` + `clang -O3 -march=native`; `Noqeri (C Compat)` compiles via `--backend=c -O3` + `gcc -O3 -march=native` (`--backend=native` was retired in `0.1.5.5`).

- **CPU:** Intel Xeon CPU @ 2.30 GHz (2 vCPUs, AVX2/FMA)
- **Toolchains:** `gcc`/`g++` 13.3.0 (`-O3 -march=native`), `clang` 18.1.3 (`-O3 -march=native`), `rustc` 1.100.0 (`-C opt-level=3 -C target-cpu=native`), `zig` 0.13.0 (`-O ReleaseFast`), `go` 1.24.3, `node` v22.23.5, `noqeri 0.1.5.5`

#### Summary (Median Execution Time across 4 Workloads)

| Implementation | Modulo (10M) | Matrix (256x256) | Sorting (2k) | Image (512x512) | Peak Exec RAM (Min–Max) | Compile Time (Range) | Peak Compile RAM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **Noqeri (`--backend=llvm -O3 --isa=avx2`)** | **0.006825 s** | 0.007993 s | 0.000597 s | 0.001399 s | **512 KB – 2.50 MB** | 0.349–0.372 s | 59.4–60.8 MB |
| **Noqeri (`--backend=c -O3`)** | 0.009883 s | 0.014980 s | **0.000472 s** | 0.001859 s | **512 KB – 2.50 MB** | 0.194–0.236 s | 19.9–22.0 MB |
| **C (`gcc -O3 -march=native`)** | 0.011927 s | **0.006755 s** | 0.000816 s | 0.001303 s | **512 KB – 2.50 MB** | **0.089–0.109 s** | **16.9–18.9 MB** |
| **C++ (`g++ -O3 -march=native`)** | 0.011071 s | 0.006927 s | 0.000820 s | **0.001287 s** | 1.62 – 3.62 MB | 0.541–0.555 s | 60.4–62.3 MB |
| **Rust (`rustc -O3 -C target-cpu=native`)** | 0.012058 s | 0.009204 s | 0.000820 s | 0.001337 s | 956 KB – 3.06 MB | 0.171–0.216 s | 51.8–56.4 MB |
| **Zig (`-O ReleaseFast`)** | 0.007582 s | 0.007908 s | 0.000843 s | 0.001348 s | **384 KB – 2.18 MB** | 9.744–10.058 s | 157.1–158.3 MB |
| **Go (`go build`)** | 0.028250 s | 0.022490 s | 0.000624 s | 0.002200 s | 1.76 – 3.76 MB | 0.247–0.271 s | 59.2–59.9 MB |
| **JavaScript (`Number`, Node v22)** | 0.043866 s | 0.069292 s | 0.010669 s | 0.011544 s | 28.12 – 31.88 MB | — (JIT) | — |
| **JavaScript (`BigInt`, Node v22)** | 0.676257 s | 0.090967 s | 0.013661 s | 0.045734 s | 29.37 – 32.24 MB | — (JIT) | — |
| **Noqeri (`VM/Interp`)** | 8.343025 s | — | — | — | 3.74 MB | — (Interp) | — |

<details>
<summary>Full per-workload breakdown (Exec Time, Exec RAM, Compile Time, Compile RAM)</summary>

| Workload | Implementation | Exec Time (s) | Exec RAM | Compile Time (s) | Compile RAM |
| --- | --- | ---: | ---: | ---: | ---: |
| Modulo | **Noqeri (`LLVM AOT`)** | **0.006825 s** | **512 KB** | 0.3674 s | 60.25 MB |
| Modulo | **Noqeri (`C Compat`)** | 0.009883 s | **512 KB** | 0.1944 s | 19.88 MB |
| Modulo | **C (`gcc -O3`)** | 0.011927 s | **512 KB** | **0.0887 s** | **16.88 MB** |
| Modulo | **C++ (`g++ -O3`)** | 0.011071 s | 1.62 MB | 0.5411 s | 60.38 MB |
| Modulo | **Rust (`rustc -O3`)** | 0.012058 s | 956 KB | 0.1713 s | 51.82 MB |
| Modulo | **Zig (`ReleaseFast`)** | 0.007582 s | **384 KB** | 9.9092 s | 157.50 MB |
| Modulo | **Go (`go build`)** | 0.028250 s | 1.76 MB | 0.2576 s | 59.22 MB |
| Modulo | **JS (`Number`)** | 0.043866 s | 28.62 MB | — (JIT) | — |
| Modulo | **JS (`BigInt`)** | 0.676257 s | 29.37 MB | — (JIT) | — |
| Modulo | **Noqeri (`VM/Interp`)** | 8.343025 s | 3.74 MB | — (Interp) | — |
| Matrix | **Noqeri (`LLVM AOT`)** | 0.007993 s | 2.00 MB | 0.3627 s | 60.75 MB |
| Matrix | **Noqeri (`C Compat`)** | 0.014980 s | 2.00 MB | 0.2357 s | 22.00 MB |
| Matrix | **C (`gcc -O3`)** | **0.006755 s** | 2.00 MB | **0.1090 s** | **18.88 MB** |
| Matrix | **C++ (`g++ -O3`)** | 0.006927 s | 3.12 MB | 0.5550 s | 62.25 MB |
| Matrix | **Rust (`rustc -O3`)** | 0.009204 s | 2.48 MB | 0.2164 s | 56.39 MB |
| Matrix | **Zig (`ReleaseFast`)** | 0.007908 s | **1.68 MB** | 9.9139 s | 157.61 MB |
| Matrix | **Go (`go build`)** | 0.022490 s | 3.26 MB | 0.2650 s | 59.39 MB |
| Matrix | **JS (`Number`)** | 0.069292 s | 31.88 MB | — (JIT) | — |
| Matrix | **JS (`BigInt`)** | 0.090967 s | 32.24 MB | — (JIT) | — |
| Sorting | **Noqeri (`LLVM AOT`)** | 0.000597 s | **512 KB** | 0.3722 s | 59.38 MB |
| Sorting | **Noqeri (`C Compat`)** | **0.000472 s** | **512 KB** | 0.2125 s | 20.62 MB |
| Sorting | **C (`gcc -O3`)** | 0.000816 s | **512 KB** | **0.1020 s** | **17.75 MB** |
| Sorting | **C++ (`g++ -O3`)** | 0.000820 s | 1.62 MB | 0.5448 s | 60.75 MB |
| Sorting | **Rust (`rustc -O3`)** | 0.000820 s | 1008 KB | 0.1983 s | 52.82 MB |
| Sorting | **Zig (`ReleaseFast`)** | 0.000843 s | **384 KB** | 10.0582 s | 158.34 MB |
| Sorting | **Go (`go build`)** | 0.000624 s | 1.76 MB | 0.2706 s | 59.38 MB |
| Sorting | **JS (`Number`)** | 0.010669 s | 28.12 MB | — (JIT) | — |
| Sorting | **JS (`BigInt`)** | 0.013661 s | 29.88 MB | — (JIT) | — |
| Image | **Noqeri (`LLVM AOT`)** | 0.001399 s | 2.50 MB | 0.3492 s | 60.62 MB |
| Image | **Noqeri (`C Compat`)** | 0.001859 s | 2.50 MB | 0.2058 s | 20.62 MB |
| Image | **C (`gcc -O3`)** | 0.001303 s | 2.50 MB | **0.0930 s** | **17.75 MB** |
| Image | **C++ (`g++ -O3`)** | **0.001287 s** | 3.62 MB | 0.5458 s | 61.12 MB |
| Image | **Rust (`rustc -O3`)** | 0.001337 s | 3.06 MB | 0.2087 s | 55.62 MB |
| Image | **Zig (`ReleaseFast`)** | 0.001348 s | **2.18 MB** | 9.7437 s | 157.08 MB |
| Image | **Go (`go build`)** | 0.002200 s | 3.76 MB | 0.2469 s | 59.86 MB |
| Image | **JS (`Number`)** | 0.011544 s | 31.00 MB | — (JIT) | — |
| Image | **JS (`BigInt`)** | 0.045734 s | 32.07 MB | — (JIT) | — |

</details>

## Project status

**Development version: `0.1.5.5`.** Version on `main`: 0.1.5.5. The version is declared by `CMakeLists.txt`, `Include/noqeri/version.hpp` and `project.nqon`. It is **not** a published `1.0` stability claim.

Current priorities include native Stage-2 compiler parity, broader conformance and portability evidence, qualified GPU/graphics execution, secure distributed recovery and completed Registry/NoeSQL integration. The repository contains working components and meaningful tests, but that is **not equivalent to a production-certified toolchain**.

Follow [the changelog](CHANGELOG.md), [production-readiness criteria](Doc/PRODUCTION_READINESS.md) and [the roadmap](Doc/ROADMAP.md). For separate ecosystem projects, see [NoeSQL](https://github.com/EMN90909/NoeSQL), [Noqeri Registry](https://github.com/EMN90909/noqeri-registry) and [Noqeri Web](https://github.com/EMN90909/noqeri-web).

## Documentation

- **Start here:** [Getting started](Doc/GETTING_STARTED.md) · [Beginner course](Doc/BEGINNER_COURSE.md) · [Language reference](Doc/LANGUAGE_REFERENCE.md)
- **Compiler:** [Toolchain](Doc/TOOLCHAIN.md) · [Self-hosting](Doc/SELF_HOSTING.md) · [Optimizer qualification](Doc/OPTIMIZATION_QUALIFICATION.md)
- **Libraries and targets:** [ABI](Doc/ABI.md) · [Platform support](Doc/PLATFORM_SUPPORT.md) · [FFI](Doc/FFI.md)
- **Application areas:** [Web views](Doc/WEB_VIEWS_V1.md) · [Graphics](Doc/RENDER3D_QUALIFICATION.md) · [PGAS](Doc/PGAS_DISTRIBUTED_ACCEPTANCE.md) · [NQON](Doc/NQON.md)

## Contributing and license

Contributions and bug reports are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md), [the code of conduct](CODE_OF_CONDUCT.md) and [SECURITY.md](SECURITY.md) before reporting security-sensitive issues.

Noqeri is dual-licensed under **MIT OR Apache-2.0**. Choose either license when using or redistributing Noqeri. See [LICENSE](LICENSE), [LICENSE-MIT](LICENSE-MIT), and [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt).

<p align="center">Built by <a href="https://noethric.xyz"><strong>Noethric</strong></a>.</p>

For the native growable integer collection ABI, cross-stage inference qualification and typed native result conventions, see [Stage-2 inference, owned collections and typed outcomes](Doc/STAGE2_OWNED_RESULTS.md).

For a precise matrix of completed vs proposed beginner syntax and native AI bindings, see [syntax and runtime implementation status](Doc/SYNTAX_IMPLEMENTATION_STATUS.md). It distinguishes verified NQRI bytecode selfhosting from unimplemented native selfhosting and unimplemented syntax proposals.
