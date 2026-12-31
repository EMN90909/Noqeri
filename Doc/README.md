# Noqeri Documentation (v0.1.6)

<p align="center"><img src="_static/noqeri-logo.webp" alt="noqeri logo" width="420"></p>

> **Documentation baseline:** `0.1.6` series · **Edition:** `2026` · **ABI:** `v2` · **License:** `MIT OR Apache-2.0`

Noqeri is a statically typed, general-purpose systems and application programming language designed for readable code, compile-time memory safety (**Leash**), explicit systems control, and JavaScript-free native web applications.

Public documentation is organized below so you can learn the language, look up exact syntax and standard-library APIs, and configure the toolchain without reading compiler internals. (Compiler-internal design notes live in [`InternalDocs/`](../InternalDocs/).)

---

## Browse by responsibility

- [Architecture](architecture/README.md) — compiler and subsystem design.
- [Specifications](specifications/README.md) — syntax, formats, ABI and contracts.
- [Experiments](experiments/README.md) — prototypes and historical measurements.
- [Development](development/README.md) — build, testing and contribution guides.
- [Guarantee status](GUARANTEE_STATUS.md) — verified scopes, open limitations and evidence.
- [Benchmark methodology](../benchmarks/README.md) — commands, hardware and raw results.

## 1. Learn Noqeri

- [Getting Started](GETTING_STARTED.md) — Install or bootstrap `noqeri`, write your first program, use `repeat` / `while`, and run sanitizer diagnostics.
- [Beginner Course](BEGINNER_COURSE.md) — Structured step-by-step introduction to Noqeri programming.
- [Beginner Language APIs](BEGINNER_LANGUAGE_APIS.md) — Everyday conventions and current boundaries.
- [Projects & Manifests](PROJECTS.md) — `project.nqon`, `noqeri.lock`, and `.stash` package distribution.
- [Workspaces & Builds](WORKSPACES_AND_BUILDS.md) — Multi-file workspaces and build profiles.

## 2. Language & Grammar Reference

- [Language Reference](LANGUAGE_REFERENCE.md) — Variables, types, control flow, generics, records, slices, `defer`, `?` / `??`, and `unsafe`.
- [Formal Grammar (1.5)](../Grammar/noqeri.grammar.md) — Complete lexical, declaration, statement, expression, and attribute grammar.
- [Lexical Reference](reference/lexical.md) — UTF-8 source rules, literals, `f"..."` interpolation, keywords, operators, and attributes.
- [Type System Reference](reference/types.md) — Primitives, fixed-width integers, pointers, arrays, slices, owned `list<T>`, generics, and conversions.
- [Control Flow, Closures & Comprehensions](reference/control-flow.md) — `if`/`else`, `repeat`, `while`, `loop`, `for-in`, `defer`, `|x| expr`, and comprehensions.
- [Error Handling & Leash Ownership](reference/errors-and-ownership.md) — `?` / `??`, `Result<T>` / `Outcome<T>`, non-lexical borrow checking, `.move()`/`.clone()`/`.drop()`, and `unsafe`.
- [Concurrency, FFI & Systems Targets](reference/concurrency-and-ffi.md) — Threads, `SendSyncChecker`, `extern`/`export`, `noqeri bindgen`, `musl` static linking, and freestanding builds.
- [Implementation Status (v0.1.6)](SYNTAX_IMPLEMENTATION_STATUS.md) — Verified hosted surface vs. Stage-2 and proposed boundaries.
- [v0.1.6 Qualification](V0_1_6_QUALIFICATION.md) — Fixed gates and remaining partial/experimental boundaries.

## 3. Standard Library Reference

- [Standard Library Index](reference/stdlib.md) — Categorized reference for all `Lib/std/*`, `Lib/security/*`, `Lib/web/*`, `Lib/ai/*`, and `Lib/test/*` modules.
- [Typed Scalar Lists](specifications/TYPED_SCALAR_LISTS.md) — Owned `list<T>` semantics and `std/list` descriptors.
- [Stage-2 Owned Results](STAGE2_OWNED_RESULTS.md) — `TypedResult<T, E>`, `Outcome<T>`, and error propagation.

## 4. Toolchain, CLI & Editors

- [Toolchain & Compiler Pipeline](TOOLCHAIN.md) — Lexer, parser, type checker, Leash verifier, NIR, optimizer, and backends.
- [CLI Reference](using/cli.md) — Every `noqeri` subcommand, optimization level, backend flag, and safety mode.
- [Editor & LSP Setup](howto/editor-setup.md) — `noqeri lsp`, `noqeri format`, VS Code, JetBrains, Vim/Neovim, and Sublime.
- [Platform Support](PLATFORM_SUPPORT.md) — Linux, macOS, Windows, and freestanding `x86_64-unknown-none`.
- [Self-Hosting](SELF_HOSTING.md) — Reproducible NQRI Stage-1/Stage-2/Stage-3 bootstrap verification.
- [Production Readiness](PRODUCTION_READINESS.md) — Release gates, `noqeri doctor`, and qualification criteria.

## 5. Systems, Memory Safety & Backends

- [Core Subsystems: Leash, Loom, NIR, Etch, Swarm & Spark](reference/subsystems.md) — Complete architecture, C/C++ APIs, and safety boundaries for all six compiler/runtime subsystems.
- [Leash Security & Ownership](LEASH_SECURITY.md) — Non-lexical borrow checking, XOR aliasing, `SendSyncChecker`, and arena lifecycles.
- [Low-Level Control](LOW_LEVEL_CONTROL.md) — Pointers, volatile memory, SIMD ISA flags, `InlineAsm`, intrinsics, and `musl` static linking.
- [ABI & FFI](ABI.md) — `noqeri_abi` v2 contract and [FFI](FFI.md) C interoperability.
- [Native Targets](NATIVE_TARGETS.md) & [Optimization Qualification](OPTIMIZATION_QUALIFICATION.md).

## 6. Web, Data, Distributed & AI Subsystems

- [Native Web Guide](WEB_NATIVE.md) & [Web Framework](WEB_FRAMEWORK.md) — JS-free HTML/CSS rendering, one-file apps, and optional reactive client.
- [Web Application Guide](WEB_APPLICATION_GUIDE.md) — canonical app/auth/dashboard/frontend/backend structure, CSS/JS asset integration, no-JavaScript editor patterns, and the current email/password authentication boundary.
- [NQON Format](NQON.md) & [NoeSQL](NOESQL.md) — Portable manifest format and native relational SQL engine.
- [PGAS Distributed](PGAS.md) & [GPU / Shaders](GPU_SHADER_V3.md) — Partitioned global address space and WebGPU WGSL / compute backends.
- [AI Framework](AI_FRAMEWORK.md) — Experimental tensor differentiation and transformer research add-on.
- [Compiler-Aware MCP](../MCP/README.md) & [Agent Skills](../Agent/skills.md) — `noqeri-mcp` stdio daemon and Edition 1.5 AI authoring rules.
