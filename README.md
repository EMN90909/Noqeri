<p align="center">
  <img src="Brand/noqeri-emblem.svg" width="210" alt="Noqeri gold and silver emblem">
</p>

<h1 align="center">Noqeri</h1>

<p align="center">
  <strong>A general-purpose language with simple syntax and explicit systems control.</strong><br>
  Statically typed. Noqeri-authored self-hosted NIR compiler, with historical C++ bootstrap/reference tooling.
</p>

<p align="center">
  <a href="https://github.com/EMN90909/Noqeri/blob/main/CHANGELOG.md"><img alt="Version 0.1.6.1 hosted compiler" src="https://img.shields.io/badge/version-0.1.6.1%20hosted%20compiler-16A34A"></a>
  <a href="LICENSE"><img alt="MIT or Apache-2.0" src="https://img.shields.io/badge/license-MIT%20OR%20Apache--2.0-2563EB"></a>
  <a href="Doc/PRODUCTION_READINESS.md"><img alt="Production-oriented hosted compiler" src="https://img.shields.io/badge/readiness-hosted%20production-16A34A"></a>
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

This repository contains the **Noqeri-authored native self-host compiler** qualified on Linux x86-64, restricted SH Lite, NIR-to-LLVM and C11 emitters, the historical C++17 bootstrap/reference compiler, the NQRI virtual machine,
libraries, test infrastructure and additional web, graphics and distributed-
computing subsystems. The hosted compiler and qualified targets are intended
for production use when built and tested on a supported platform. Native
self-hosting is qualified only within the documented Linux x86-64 Stage-4 to
Stage-5 reproducibility scope; it must not be generalized to other targets.
Experimental subsystems are marked below and in their documentation. It is
available under **MIT OR Apache-2.0**; see [licensing](LICENSES.md).

## Start here

- [Documentation by responsibility](Doc/README.md): architecture, specifications, experiments and development.
- [What is actually verified](Doc/GUARANTEE_STATUS.md): current guarantees, evidence and limitations.
- [Reproducible benchmarks](benchmarks/README.md): methodology, raw samples and commands.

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
[advanced matrix API](Doc/experiments/AI_MATRIX_ADVANCED.md). The trainer is still a
bounded single-head research implementation rather than full LLM pretraining.

See [AI and language-model patch guide](Doc/AI_PATCH_V0_1_4.md). Post-tag
binary add-ons are shipped separately from the immutable v0.1.4 original.

## Native web app preview (v0.1.4)

For the shortest native web workflow:

```sh
noqeri web frontend app.noqeri dist
noqeri web app app.noqeri
NOQERI_WEB_HOST=0.0.0.0 PORT=8080 noqeri web backend app.noqeri
```

`frontend` emits static HTML/CSS without Node.js or JavaScript. `app` and
`backend` run the one-file/full-stack native server. See `llms.txt`,
`llms-full.txt`, and `llms-quickstart.txt` for AI-facing documentation; the
compiler-aware MCP contract lives in `MCP/`.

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

**Prerequisites:** Git, a **C toolchain (`gcc`/`clang`)** for linking runtime stubs (plus CMake **3.16+** and a **C++17 compiler** if building the optional C++ fallback oracle).

**Selfhost NIR Native Compiler (Default, Linux)**

```sh
git clone https://github.com/EMN90909/Noqeri.git
cd Noqeri

bash scripts/bootstrap-native.sh

./build-selfhost-native/noqeri-stage4-native --version
./build-selfhost-native/noqeri-stage4-native check examples/hello.noqeri
./build-selfhost-native/noqeri-stage4-native build-exe benchmarks/suite/bench_modulo_heavy.noqeri -o /tmp/nq_mod
/tmp/nq_mod
./build-selfhost-native/noqeri-stage4-native compile-llvm examples/hello.noqeri /tmp/hello.ll
./build-selfhost-native/noqeri-stage4-native rev verify examples/smart_irrigation/main.noqeri
./build-selfhost-native/noqeri-shlite build-exe examples/hello.noqeri -o /tmp/hello_shlite
```

**C++ Stage-0 / Oracle Build (Linux / macOS / optional runtime tools)**

```sh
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

NQON is a separate text data format, **not** the compiled bytecode format. Read [NQON's specification](Doc/NQON.md), [NQONL streaming records](Doc/NQONL.md), the [NQNX binary layout](Doc/specifications/NQNX.md), or [Getting started](Doc/GETTING_STARTED.md). The local [§11 benchmark gate](Doc/BENCHMARK_GATE.md) performs the required five-run median check without GitHub Actions.

## Web, database, WebSocket and AI hardening

The [October 2026 framework hardening matrix](Doc/development/FRAMEWORK_HARDENING_2026_10.md)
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
| **NQRI bootstrap** | SHA-256-pinned Stage-1 seed; Stage-2/Stage-3 bytecode rebuild and byte-equality check through a C++ NQRI VM | Separate reproducibility proof; not native-code evidence |
| **Web development** | Native web and application frontends, static/SSR builds, server actions, routes, sessions, validation, CSRF, authz, CSS motion, View Transitions and one-file applications without Node.js or `.mjs` | Browser-only async loads, WebSockets, DOM hydration and fragment navigation use the optional bounded client-reactivity path |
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
**native-code self-hosting is qualified on Linux x86-64 only**; the [Stage-2 NQRI bytecode and execution checks passed](https://github.com/EMN90909/Noqeri/actions/runs/40371256165) after resolving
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
<summary><strong>Web applications built from Noqeri</strong></summary>

The native web toolchain builds static sites and server-rendered applications from Noqeri `view` blocks, including server actions, layouts, dynamic routes, sessions, validation, CSRF and authorization. It can build a directory project or a single source file; the source file is the only required input and `.NQON` is optional:

```sh
./build/noqeri web build examples/native_web_static dist-web
./build/noqeri web build-app examples/native_web_single_file.noqeri dist-app
./build/noqeri web run examples/native_web_single_file.noqeri
./build/noqeri web serve-app examples/native_web_fullstack 8080 /tmp/app-state.nqkv
```

These native paths emit HTML/CSS and server responses without Node.js, JavaScript, or `.mjs` files. Declared motion, scroll effects and document page transitions lower to CSS/browser primitives with reduced-motion handling; ordinary links remain the fallback. `build-app` also emits `noqeri-application.json` for a native window/WebView host. The optional `build-client` and `NOQERI_WEB_REACTIVE=1` paths add bounded async loads, WebSockets, hydration, in-place route reconciliation and imperative Web Animations API control. The HTML-first view frontend also supports explicit local WASM islands for compute-heavy browser work while retaining native SSR. See [Web frontend architecture](Doc/WEB_FRONTEND.md) · [Web Views](Doc/WEB_VIEWS_V1.md) · [Motion](Doc/WEB_MOTION.md), [native web](Doc/WEB_NATIVE.md), and [web implementation status](Doc/experiments/WEB_PROJECT_STATUS.md).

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

These formats have distinct roles: NQON handles structured objects, NQONL handles streams of those records, NQNX targets model exchange, and NQSV targets tabular data. See the [NQON specification](Doc/NQON.md), [NQONL specification](Doc/NQONL.md), and [NQNX format documentation](Doc/specifications/NQNX.md).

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

## Repository health summary

The hosted compiler is the production-oriented release surface. Native
machine-code self-hosting remains intentionally outside that claim until its
qualification gates pass. The health picture is reported in two dimensions:

| Signal | Meaning | Evidence |
| :--- | :--- | :--- |
| Hosted compiler correctness | Required hosted compiler, runtime and language checks pass | Required GitHub Actions checks and release qualification workflows |
| Hosted compiler performance | No recorded benchmark workload exceeds its runner-specific regression budget | [`llvm-benchmark-gate.yml`](.github/workflows/llvm-benchmark-gate.yml) |
| Cross-language performance | Noqeri is compared with C, C++, Rust, Zig, Go, Nim, Node.js and Python on a pinned GitHub Actions runner | [`multilang-benchmark.yml`](.github/workflows/multilang-benchmark.yml) and its uploaded JSON artifact |
| Native self-hosting | Qualified on Linux x86-64 Stage-4..Stage-5; other targets remain separate qualification work | [`Doc/SELF_HOSTING.md`](Doc/SELF_HOSTING.md) |

GitHub Actions benchmark values are runner-specific and must include the
commit, runner image and toolchain versions. They must not be treated as
directly interchangeable with the historical local Intel Xeon measurements.

## Benchmarks

Reproduced locally with [`benchmarks/suite/rebuild_and_benchmark.sh`](benchmarks/suite/rebuild_and_benchmark.sh) (`Noqeri 0.1.6`, 1 compile warmup + 3 timed builds; 2 runtime warmups + 5 timed runs for compiled/JS and 1+2 for heavy Python; kernel `ru_maxrss` via `vfork`+`wait4` in [`harness_rss.c`](benchmarks/suite/harness_rss.c); deterministic output checksum verified on every run). Full per-version historical reports for `v0.1.5.1` through `v0.1.5.5` are in [`benchmarks/reports/`](benchmarks/reports/README.md).

- **CPU:** Intel Xeon CPU @ 2.30 GHz (2 vCPUs, AVX2/FMA)
- **Toolchains:** `gcc`/`g++` 13.3.0 (`-O3 -march=native`), `clang` 18.1.3 (`-O3 -march=native`), `rustc` 1.100.0 (`-C opt-level=3 -C target-cpu=native`), `zig` 0.13.0 (`-O ReleaseFast`), `go` 1.24.3, `nim` 1.6.14 (`-d:release --opt:speed --passC:-march=native`), `node` v22.23.5, `python3` 3.12.16, `noqeri 0.1.6`

#### Summary (Median Execution Time, RAM & Compile Time — `v0.1.6`)

| Implementation | Modulo (10M) | Matrix (256x256) | Sorting (2k) | Image (512x512) | Peak Exec RAM (Min–Max) | Compile Time (Range) | Peak Compile RAM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **Noqeri (`--backend=llvm -O3 --isa=avx2`)** | **0.006798 s** | 0.008000 s | 0.000636 s | 0.001432 s | **512 KB – 2.50 MB** | 0.219–0.242 s | 57.9–59.3 MB |
| **Noqeri (`--backend=c -O3`)** | 0.009900 s | 0.015056 s | **0.000444 s** | 0.002015 s | **512 KB – 2.50 MB** | 0.172–0.210 s | 17.5–18.8 MB |
| **C (`gcc -O3 -march=native`)** | 0.011746 s | **0.006902 s** | 0.000848 s | **0.001336 s** | **512 KB – 2.50 MB** | **0.094–0.113 s** | **16.9–18.9 MB** |
| **C++ (`g++ -O3 -march=native`)** | 0.012644 s | 0.006930 s | 0.000891 s | 0.001415 s | 1.62 – 3.62 MB | 0.558–0.615 s | 60.4–62.3 MB |
| **Rust (`rustc -O3 -C target-cpu=native`)** | 0.012663 s | 0.009479 s | 0.000813 s | 0.001491 s | 956 KB – 2.98 MB | 0.188–0.219 s | 51.9–56.3 MB |
| **Zig (`-O ReleaseFast`)** | 0.007547 s | 0.008416 s | 0.000766 s | 0.001355 s | **384 KB – 2.18 MB** | 10.530–10.756 s | 157.3–158.0 MB |
| **Go (`go build`)** | 0.028623 s | 0.023011 s | 0.000628 s | 0.002358 s | 1.76 – 3.76 MB | 0.271–0.314 s | 59.0–60.0 MB |
| **Nim (`nim -d:release --opt:speed`)** | 0.021505 s | 0.042235 s | 0.002011 s | 0.002490 s | 768 KB – 2.75 MB | 1.160–1.211 s | 61.0–61.1 MB |
| **JavaScript (`Number`, Node v22)** | 0.045588 s | 0.066714 s | 0.011391 s | 0.012129 s | 28.12 – 32.12 MB | — (JIT) | — |
| **JavaScript (`BigInt`, Node v22)** | 0.672893 s | 0.097467 s | 0.011906 s | 0.047475 s | 29.50 – 32.25 MB | — (JIT) | — |
| **Python 3 (`CPython 3.12`)** | 2.983363 s | 4.347426 s | 0.338378 s | 0.236834 s | 7.12 – 17.12 MB | — (Interp) | — |
| **Noqeri (`VM/Interp`)** | 7.547655 s | — | — | — | 3.80 MB | — (Interp) | — |

#### Boot / Warmup, Memory Bandwidth & Heavy Workloads (`--suite extended`, `v0.1.6`)

| Implementation | Boot / Warmup | Bandwidth (64 MiB / 256 MiB) | Modulo Heavy (100M) | Matrix Heavy (512x512) | Sort Heavy (8k) | Image Heavy (1024x1024) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| **Noqeri (`LLVM AOT`)** | 0.000319 s (384 KB) | 0.070906 s (3.79 GB/s) | **0.068737 s** (512 KB) | 0.074258 s (6.38 MB) | 0.01279 s | 0.007642 s (8.38 MB) |
| **Noqeri (`Selfhost NIR`)** | 0.001700 s (384 KB) | 0.077446 s (3.47 GB/s) | 0.144852 s (512 KB) | 0.092524 s (6.38 MB) | 0.026665 s (640 KB) | 0.010049 s (8.38 MB) |
| **Noqeri (`C Compat`)** | **0.000280 s** (384 KB) | 0.075374 s (3.56 GB/s) | 0.098096 s (512 KB) | 0.111064 s (6.38 MB) | — | 0.008230 s (8.38 MB) |
| **C (`gcc -O3`)** | 0.002039 s (384 KB) | 0.076143 s (3.53 GB/s) | 0.117227 s (512 KB) | 0.080223 s (6.38 MB) | 0.012749 s (640 KB) | 0.006898 s (8.38 MB) |
| **C++ (`g++ -O3`)** | 0.003413 s (1.50 MB) | 0.087331 s (3.07 GB/s) | 0.112149 s (1.62 MB) | 0.080659 s (7.38 MB) | 0.006839 s (1.75 MB) | 0.007701 s (9.38 MB) |
| **Rust (`rustc -O3`)** | 0.002587 s (848 KB) | 0.069737 s (3.85 GB/s) | 0.125941 s (956 KB) | 0.076627 s (6.93 MB) | 0.012546 s (1004 KB) | 0.007064 s (8.93 MB) |
| **Zig (`ReleaseFast`)** | 0.000390 s (384 KB) | **0.068122 s** (**3.94 GB/s**) | 0.075228 s (384 KB) | **0.068754 s** (6.00 MB) | 0.010301 s (384 KB) | **0.006787 s** (8.00 MB) |
| **Go (`go build`)** | 0.001818 s (1.77 MB) | 0.084895 s (3.16 GB/s) | 0.283364 s (1.76 MB) | 0.172040 s (7.89 MB) | 0.012888 s (1.76 MB) | 0.010697 s (9.89 MB) |
| **Nim (`nim -d:release`)** | 0.002136 s (640 KB) | 0.098760 s (2.72 GB/s) | 0.217813 s (768 KB) | 0.329604 s (6.75 MB) | 0.012967 s (896 KB) | 0.011016 s (8.75 MB) |
| **JavaScript (`Number`, Node v22)** | 0.060182 s (23.75 MB) | 0.190041 s (1.41 GB/s) | 0.779146 s (29.37 MB) | 0.795560 s (34.12 MB) | 0.116902 s (28.75 MB) | 0.082994 s (32.00 MB) |
| **Python 3 (`CPython 3.12`)** | 0.023668 s (7.00 MB) | 5.638338 s (0.05 GB/s) | 31.894074 s (7.12 MB) | 36.071187 s (21.25 MB) | 5.190167 s (7.50 MB) | 0.979532 s (47.25 MB) |

> **Notes on Extended Results:**
> - **Multi-Arch Freestanding Direct-Syscall `_start` Boot:** Noqeri `boot` compiles with `--freestanding` to a ~4.8 KB static Linux ELF binary using a target-guarded naked `_start` shim (`x86_64` `exit_group=231`, `aarch64` `exit_group=94`, `riscv64` `exit_group=94`, bypassing glibc startup and `.init_array`), achieving `0.000280 s` (`C Compat`) / `0.000319 s` (`LLVM AOT`) cold-start wall time and `384 KB` RSS.
> - **Sorting equivalence:** `bench_sort.noqeri` and `bench_sort_heavy.noqeri` use the same deterministic insertion-sort workload as every comparison language.

#### GitHub Actions Multi-Language Benchmark (`Run 51996943574`, `07a8447`, `Intel(R) Xeon(R) 6975P-C`, 4 vCPUs)

| Implementation | Boot | Bandwidth | Modulo Heavy | Matrix Heavy | Sort Heavy | Image Heavy |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| **Noqeri (`Selfhost NIR`)** | 0.000100 s | 0.028326 s | 0.023524 s | 0.032812 s | 0.004375 s | **0.002410 s** |
| **Noqeri (`SH LLVM`)** | 0.000398 s | 0.032658 s | 0.052116 s | 0.044668 s | 0.005033 s | 0.002726 s |
| **Noqeri (`SH Lite`)** | **0.000099 s** | **0.027807 s** | **0.023506 s** | 0.033203 s | 0.004375 s | 0.002429 s |
| **Noqeri (`LLVM AOT`)** | **0.000099 s** | 0.029921 s | 0.040459 s | 0.034994 s | **0.004274 s** | 0.002464 s |
| **Noqeri (`C Compat`)** | 0.000104 s | 0.031016 s | 0.052104 s | 0.057555 s | 0.005903 s | 0.002899 s |
| **C (`gcc -O3`)** | 0.000376 s | 0.030646 s | 0.056989 s | 0.026986 s | 0.005969 s | 0.002697 s |
| **C++ (`g++ -O3`)** | 0.000750 s | 0.035850 s | 0.052365 s | 0.027676 s | 0.005884 s | 0.003000 s |
| **Rust (`rustc -O3`)** | 0.000486 s | 0.028402 s | 0.054126 s | 0.029558 s | 0.005675 s | 0.002956 s |
| **Zig (`-OReleaseFast`)** | 0.000143 s | 0.029828 s | 0.042324 s | **0.024295 s** | 0.004291 s | 0.002678 s |
| **Go** | 0.000707 s | 0.036472 s | 0.085002 s | 0.115745 s | 0.006451 s | 0.005137 s |
| **Nim** | 0.000445 s | 0.042941 s | 0.103854 s | 0.147970 s | 0.009716 s | 0.004223 s |
| **JavaScript (`Node.js`)** | 0.018727 s | 0.093136 s | 0.443468 s | 0.229863 s | 0.033586 s | 0.024865 s |
| **Python** | 0.011441 s | 1.418350 s | 8.382703 s | 9.724844 s | 1.445106 s | 0.263464 s |
> - **AI/Training Tiled GEMM + Backward Gradients:** `Include/noqeri/compute_runtime.h` and `Runtime/native/compute_runtime.cpp` provide multi-level cache-tiled, B-panel-packed, register-blocked, Swarm-parallel GEMM kernels (`nq_compute_gemm_{f32,f64,bf16_f32,f16_f32,batched_f32,batched_f64}`) with transpose flags, fused bias + `ReLU`/`GELU`/`SiLU` epilogues, and backward gradient kernels (`nq_compute_act_backward_{f32,f64}`, `nq_compute_gemm_backward_{f32,f64}` for `dA`, `dB`, `dbias`).

#### Supported SIMD / Vector Extensions (`--isa`)

| Extension / ISA | Architecture | Vector Width | Best For & Device Reality |
| --- | --- | --- | --- |
| **SSE2 / SSE4.2** (`sse2`, `sse4.2`) | x86-64 | 128-bit (XMM) | Universal baseline on every 64-bit x86 CPU (including older laptops/Celerons); SSE4.2 adds string/CRC helpers. |
| **AVX2 + FMA** (`avx2`, `avx2+fma`) | x86-64 | 256-bit (YMM) | Sweet spot on modern x86 CPUs (Intel Haswell+ / AMD Excavator+); FMA fuses multiply-add into one rounding step. |
| **AVX-512 / AVX10** (`avx512`, `avx10`) | x86-64 | 512-bit (ZMM) | Wide vectors + per-lane mask registers (`k0`–`k7`); great on modern servers/select cores, not on all consumer/older chips. |
| **ARM NEON** (`neon`) | ARM64 (AArch64) | 128-bit (Q regs) | Standard SIMD on Android phones, Raspberry Pi/ARM SBCs, and Apple Silicon. |
| **ARM SVE / SVE2** (`sve`, `sve2`) | ARM64 | 128–2048-bit (scalable) | Vector-length agnostic or fixed-width SIMD on newer ARM cores. |
| **RISC-V RVV** (`rvv`) | RISC-V | Scalable vector length | Vector extensions for RISC-V hardware. |

> **Practical ISA & CI Gate Notes:**
> - **Runtime dispatch vs. compile-time ISA flag:** Compiling a binary with `-mavx2 -mfma` or `-march=rv64gcv` still targets that feature set for the compiled code. If you ship a prebuilt binary to a host with only `sse2` or plain `armv8-a+simd`, `hostSupportsIsa` selects the right kernel at runtime when multiple versions or dispatchers exist, whereas a single ISA-flagged binary still requires a matching CPU.
> - **Keeping `BASELINES_BY_ISA` synced with host drift:** `benchmarks/suite/median_gate.py` checks against recorded per-ISA baselines (`BASELINES_BY_ISA`); keep those baselines matched to the runner class so noisy container jitter does not trip CI.
> - **Static `musl` / 384 KB RSS floor:** Using `build-exe` (or `--static` / `--libc=musl` on Linux with `musl-gcc`), combined with `-ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -fomit-frame-pointer -Wl,--gc-sections -Wl,--as-needed -Wl,--strip-debug`, drops standalone compute peak RSS from `512 KB` (glibc) down to **`384 KB`** (matching Zig `ReleaseFast`).
> - **Leash Security & Swarm Scaling:** See [`Doc/LEASH_SECURITY.md`](Doc/LEASH_SECURITY.md) for Leash's static guarantees, `unsafe`/FFI/integer-overflow boundaries, Swarm (`Weave`/`Anchor`/`Gaze`/`Tide`) memory-bandwidth scaling, and why standalone `build-exe` wall-clock timings (`harness_rss`) include ~0.3 ms process startup vs. `median_gate.py`'s internal `noqeri_entry` timer.
> - **Low-Level Hardware & Arena Control:** See [`Doc/LOW_LEVEL_CONTROL.md`](Doc/LOW_LEVEL_CONTROL.md) for explicit pointer/slice/record layout, SIMD ISA flags, `InlineAsm` & CPU intrinsics (`x86.pause`, `x86.rdtsc`, `x86.halt`, `compiler.fence`), Leash arena FFI, and `musl` static linking.

<details>
<summary>Full v0.1.5.5 per-workload breakdown & historical v0.1.5.1–v0.1.5.5 links</summary>

- Detailed `v0.1.5.5` report: [`benchmarks/reports/v0.1.5.5.md`](benchmarks/reports/v0.1.5.5.md)
- Historical releases: [`v0.1.5.1`](benchmarks/reports/v0.1.5.1.md) · [`v0.1.5.2`](benchmarks/reports/v0.1.5.2.md) · [`v0.1.5.3`](benchmarks/reports/v0.1.5.3.md) · [`v0.1.5.4`](benchmarks/reports/v0.1.5.4.md) · [`Cross-version summary`](benchmarks/reports/README.md)

| Workload | Implementation | Exec Time (s) | Exec RAM | Compile Time (s) | Compile RAM |
| --- | --- | ---: | ---: | ---: | ---: |
| Modulo | **Noqeri (`LLVM AOT`)** | **0.006517 s** | **512 KB** | 0.2278 s | 59.75 MB |
| Modulo | **Noqeri (`C Compat`)** | 0.009349 s | **512 KB** | 0.1804 s | 18.50 MB |
| Modulo | **C (`gcc -O3`)** | 0.010990 s | **512 KB** | **0.0889 s** | **16.88 MB** |
| Modulo | **C++ (`g++ -O3`)** | 0.010417 s | 1.62 MB | 0.5064 s | 60.38 MB |
| Modulo | **Rust (`rustc -O3`)** | 0.011423 s | 1004 KB | 0.1651 s | 51.83 MB |
| Modulo | **Zig (`ReleaseFast`)** | 0.007061 s | **384 KB** | 9.4992 s | 157.65 MB |
| Modulo | **Go (`go build`)** | 0.027910 s | 1.76 MB | 0.2618 s | 58.88 MB |
| Modulo | **JS (`Number`)** | 0.042150 s | 28.75 MB | — (JIT) | — |
| Modulo | **JS (`BigInt`)** | 0.660488 s | 29.50 MB | — (JIT) | — |
| Modulo | **Noqeri (`VM/Interp`)** | 7.907252 s | 3.73 MB | — (Interp) | — |
| Matrix | **Noqeri (`LLVM AOT`)** | 0.008078 s | 2.00 MB | 0.2445 s | 60.00 MB |
| Matrix | **Noqeri (`C Compat`)** | 0.014819 s | 2.00 MB | 0.2097 s | 20.50 MB |
| Matrix | **C (`gcc -O3`)** | **0.006511 s** | 2.00 MB | **0.1061 s** | **18.88 MB** |
| Matrix | **C++ (`g++ -O3`)** | 0.006698 s | 3.12 MB | 0.5498 s | 62.25 MB |
| Matrix | **Rust (`rustc -O3`)** | 0.009243 s | 2.47 MB | 0.2080 s | 56.34 MB |
| Matrix | **Zig (`ReleaseFast`)** | 0.007995 s | **1.68 MB** | 9.5605 s | 157.62 MB |
| Matrix | **Go (`go build`)** | 0.021151 s | 3.26 MB | 0.2439 s | 59.41 MB |
| Matrix | **JS (`Number`)** | 0.063198 s | 31.87 MB | — (JIT) | — |
| Matrix | **JS (`BigInt`)** | 0.085499 s | 32.00 MB | — (JIT) | — |
| Sorting | **Noqeri (`LLVM AOT`)** | 0.000578 s | **512 KB** | 0.2331 s | 58.62 MB |
| Sorting | **Noqeri (`C Compat`)** | **0.000422 s** | **512 KB** | 0.1890 s | 19.25 MB |
| Sorting | **C (`gcc -O3`)** | 0.000743 s | **512 KB** | **0.0999 s** | **17.75 MB** |
| Sorting | **C++ (`g++ -O3`)** | 0.000825 s | 1.62 MB | 0.5187 s | 60.75 MB |
| Sorting | **Rust (`rustc -O3`)** | 0.000809 s | 1.05 MB | 0.1847 s | 52.82 MB |
| Sorting | **Zig (`ReleaseFast`)** | 0.000855 s | **384 KB** | 9.5161 s | 158.15 MB |
| Sorting | **Go (`go build`)** | 0.000508 s | 1.76 MB | 0.2398 s | 59.60 MB |
| Sorting | **JS (`Number`)** | 0.009137 s | 28.12 MB | — (JIT) | — |
| Sorting | **JS (`BigInt`)** | 0.011710 s | 30.00 MB | — (JIT) | — |
| Image | **Noqeri (`LLVM AOT`)** | 0.001445 s | 2.50 MB | 0.2238 s | 59.88 MB |
| Image | **Noqeri (`C Compat`)** | 0.001828 s | 2.50 MB | 0.1793 s | 19.25 MB |
| Image | **C (`gcc -O3`)** | 0.001293 s | 2.50 MB | **0.0856 s** | **17.75 MB** |
| Image | **C++ (`g++ -O3`)** | 0.001329 s | 3.62 MB | 0.5244 s | 61.12 MB |
| Image | **Rust (`rustc -O3`)** | 0.001341 s | 3.05 MB | 0.1955 s | 55.65 MB |
| Image | **Zig (`ReleaseFast`)** | **0.001282 s** | **2.18 MB** | 9.4430 s | 157.04 MB |
| Image | **Go (`go build`)** | 0.001963 s | 3.76 MB | 0.2402 s | 59.93 MB |
| Image | **JS (`Number`)** | 0.014665 s | 31.12 MB | — (JIT) | — |
| Image | **JS (`BigInt`)** | 0.047694 s | 32.05 MB | — (JIT) | — |

</details>

## Project status

**Current hosted compiler: `0.1.6.1` (language `0.1.6`).** The version is declared by `CMakeLists.txt`, `Include/noqeri/version.hpp` and `project.nqon`. This is a production-oriented pre-1.0 compiler release; native self-hosting, GPU execution, distributed failover and some platform packages remain separately qualified and must not be inferred from the hosted compiler claim.

Current priorities include native Stage-2 compiler parity, broader conformance and portability evidence, qualified GPU/graphics execution, secure distributed recovery and completed Registry/NoeSQL integration. These are tracked as separate qualification areas; they do not change the production status of the hosted compiler on its supported targets.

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
