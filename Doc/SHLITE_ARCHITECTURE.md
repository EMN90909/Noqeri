# SHLite Architecture & Qualification Profile (Provisional)

> **Provisional Identity Notice:** Baseline repository commit `99112bcb8c776971c4f764d5d86225ba41d9ac95` contained historical prose references to `SH-Lite` (`Changes.MD/02`, `Changes.MD/06`) but no identifiable `SHLite` source implementation or specification. Per project engineering policy, `SHLite` is implemented here as an explicitly scoped, provisional **Self-Hosted Lite** compiler profile built on Noqeri's canonical lexer, parser, type system, and NIR contract—not a second incompatible language.

---

## 1. Design Principles
- **One Language Specification:** Uses `Compiler/selfhost/lexer.noqeri`, `parser*.noqeri`, `semantic_program.noqeri`, `lower.noqeri`, and canonical `Compiler/selfhost/nir.noqeri` opcodes. It never invents custom semantics or silently miscompiles unsupported syntax.
- **Fast, Bounded, Deterministic:** Single linear fast-path configuration (`nqOptLevelNone` / lightweight fold + direct x86-64 ELF64 or freestanding `_start` emission) avoiding heavy speculative loop transformations for fast edit-compile-test loops and constrained hosts.
- **Fail-Closed Diagnostics:** Unsupported constructs in the SHLite profile (`effect` blocks needing dynamic runtime journals, `swarm` parallel dispatch, multi-generic monomorphization beyond core scalar/array/slice/record subset, inline asm) fail explicitly with clear status codes rather than emitting bad code.

## 2. Supported SHLite Subset (Linux x86-64 & Freestanding ELF64)
- **Types:** `int`, `i8`–`i64`, `u8`–`u64`, `isize`, `usize`, `bool`, fixed arrays `[T; N]`, slices `[]T`, `*T` / `*volatile T` (strictly gated by lexical `unsafe { ... }`).
- **Control Flow:** Functions (`fn`/`function`), parameters, `return`, `let`/`const`, `if`/`else`, `while`, `break`/`continue`, recursion, integer arithmetic & comparisons, bounds-checked indexing (`boundsCheck`).
- **Targets & Invocation:**
  - `noqeri-stage4-native build-exe --profile=shlite [--freestanding] <src.noqeri> -o <out>`
  - Standalone lightweight compiler driver binary: `build-selfhost-native/noqeri-shlite` (linking only the compact SHLite subset without optional C++ components).

## 3. Qualification Gates
- **Conformance:** Cross-backend test suite compares SHLite outputs and expected traps against Selfhost NIR (`-O2`), Portable C11, and LLVM AOT on the documented SHLite corpus (`tests/shlite_conformance_test.sh`).
- **Determinism:** Two independent runs produce 100% bit-for-bit identical `.o` ELF objects and linked executables.
- **Performance & Size Baselines:** Measured compile latency, peak compiler RSS, compiler binary size, and executable checksum equivalence via `benchmarks/suite/rebuild_and_benchmark.py`.
