# Changelog

## 0.1.6.1 — 2026-12-30 (portable SDK patch)

- Correct the release provenance: build from the exact commit tagged by the new release, without changing the original v0.1.6 tag.
- Package and execute the hosted SDK on Linux x86-64/ARM64, Windows x86-64, and macOS Intel/Apple Silicon. Publish only after the whole matrix and archive checksum verification succeed.
- Keep the Noqeri language version at 0.1.6 and ABI v2; this is a compiler/SDK patch, not a new language or platform-signing qualification.

## 0.1.6 — 2026-12-24 (REV language core, Stashes and qualification gates)

- Promote REV effect declarations, `uses` capabilities and typed effect calls into the compiler AST, type checker and NIR rather than treating them as runtime-only metadata.
- Complete the tracked legacy-package-to-Stashes rename and make current archive defaults and compatibility checks explicit for v0.1.6.
- Fix the compiler-speed grammar test link so REV symbols are linked, harden REV tests against Release-build side-effect loss from `assert`, and require the REV language-core target on cross-platform CI.
- Align MCP metadata and initialize responses with v0.1.6 and enforce the JSON-RPC `result`/`error` response contract in the stdio smoke test.
- Add benchmark workload-equivalence verification and remove the Noqeri-only heavy radix-sort comparison so cross-language results use the same deterministic insertion-sort workload.

## 0.1.5.7 — 2026-12-14 (SDK, MCP and cloud-build alignment)

- Align compiler, language, manifest and SDK metadata at `0.1.5.7`.
- Keep `noqeri mcp` as the canonical MCP tunnel command and expose the current SDK version through the native MCP server.
- Keep remote cloud compilation available through `noqeri build --remote`, including returned job and endpoint URL metadata.

## 0.1.5.6 — 2026-12-07 (production-oriented hosted compiler)

- **Hosted compiler qualification**: The C++17 hosted compiler, ABI v2 and NQON manifest tooling are production-oriented on their qualified hosted targets. Native machine-code self-hosting remains a separate, explicitly unqualified milestone.
- **C ABI & FFI Library Linking**: Added `-l<lib>`, `-L<dir>`, `-I<dir>`, and `--link=<file.c|.o|.a|.so>` support to `noqeri build` / `build-exe` compatibility mode so Noqeri programs can import and link external C libraries (`libm`, `NQON` C11, BLAS/vendor libraries) directly via `@abi("C") extern function`.
- **AI & Low-Level Kernel Families**: Added `Include/noqeri/kernel_families.h`, `Runtime/native/kernel_families.c`, and `Lib/ai/kernels.noqeri` covering cache-blocked tiled GEMM + vendor BLAS dispatch hooks, low-bit quantization (`F16`/`BF16`/`FP8`/`NF4`/`MXFP4`/`INT8`/`INT4`), GGML-style block/ternary dot products (`Q8_0`/`Q4_0`/`TQ1_0`), and T-MAC/TL1-style lookup-table ternary GEMV.
- **NQON `>` Latest Version Resolution**: Upgraded `project.nqon` parser (`Compiler/bootstrap/package_host.cpp`), `sdk_registry.cpp`, and `Runtime/package-manager.mjs` to resolve `>` to the latest non-yanked version in the Stashes registry.

## 0.1.5.2 — development candidate

- Add opt-in direct LLVM scalar NIR lowering, without the C bridge for the supported subset.
- Check array/view extent before constructing an explicitly sized slice; reject invalid or unmanaged extents in checked interpreter mode.
- Advance public compiler/manifest version and retain ABI v2 compatibility for earlier 0.1.5-family STASH archives.
- Add component and AOT regression tests. Full release qualification remains outstanding; not a production/stable release.

## 0.1.5.1 — 2026-11-22 (AVX2 direct native, LLVM AOT, AI runtime, and strict .stash archives)

- Direct Native Backend (`--backend=native -O3`) optimization cycle:
  - General AVX2 4-lane/unrolled counted-loop vectorizer with runtime CPUID/XGETBV verification, invariant `hi32` hoisting, 32-bit exact Barrett modulo, and `vpmuludq` fast multiplication.
  - Extended-basic-block and exit `Cast` copy propagation, dead local variable store elimination, latch def folding, decrementing induction loop bounds elimination, and `PtrOffset` displacement folding.
- LLVM AOT (`--backend=llvm -O3`) & Portable C Backend improvements:
  - Skip odd/even 2x NIR unrolling on memory-accessing loops (`LoadMemory`/`StoreMemory`) so Clang auto-vectorizes image and matrix kernels contiguously.
  - Non-aliasing scalar locals (`r_*`/`v_*`), non-escaping `directAllocs` arrays, cold trap attributes, and unsigned div/mod fastpaths.
- AI SDK optimizations:
  - Runtime CPUID-dispatched AVX2+FMA 4x8 microkernel GEMM in `ai_framework_tensor.cpp`, cache-blocked `lm_runtime.cpp`, and contiguous raw-pointer `AdamWOptimizer::step`.
- Strict `.stash` (`STASH\x01`) Archive Loader, Verifier & Compiler Hookup:
  - Header/table validation, `stashes.toml` parser, `0.1.5`/`0.1.5.1` + ABI v2 version gate, `adler32` frame/entry + SHA-256 verification, path traversal/symlink rejection, `ModuleGraph` resolution, and `tests/cpp/stash_archive_test.cpp`.
- Universal version alignment to `0.1.5.1`.

## 0.1.5 — 2026-11-22 (native self-hosting and direct native optimizations)

- Full native self-hosting achieved on Linux x86-64 with automated bit-for-bit Stage-4 == Stage-5 reproducibility verification.
- Direct Native Backend optimization lifecycle:
  - Eliminated trampoline branch stubs and live-range elongation through in-place phi copy placement.
  - Linear-scan register allocation priority tuned for active loop registers with constant 32-bit immediate filtering.
  - Direct pointer register forward propagation in LoadMemory, StoreMemory, and PtrOffset addressing modes.
  - Multi-language benchmark suite: Direct Native execution optimized across Modulo, Matrix multiplication, Insertion sort, and Image buffer rendering.
  - Universal version alignment to 0.1.5 across manifests, CMake, headers, documentation, and build targets.

### 2026-10-26 — verified Stage-2 bytecode parity and native AI bindings

- Fixed Stage-0 record/array address-of corruption, validated with AddressSanitizer and executable Stage-2 parser/NIR regression.
- Reproduced and pinned a new byte-identical Stage-1 NQRI compiler from GCC/Clang builds; Stage-2 and Stage-3 NQRI compilers rebuilt byte-identically.
- Proved actual Stage-2 NQRI compilation/execution for `repeat`, fixed array/slice `for-in`, and typed expression-bodied functions.
- Added Linux x86-64 native SSE2 floating-point arithmetic and opt-in typed Noqeri-to-native AI GEMM/softmax/SGD APIs, including caller-buffer validation and end-to-end execution tests.
- **Not included**: automatic unannotated function signature inference, growable List/anonymous record literals, typed interpolation, lambdas, `?.`/`??`/typed `?`, full iteration protocol, complete autodiff/transformer API, or native machine-code self-hosting.
- Verified capability matrix: [Doc/SYNTAX_IMPLEMENTATION_STATUS.md](Doc/SYNTAX_IMPLEMENTATION_STATUS.md).


### 2026-10-26 — syntax simplicity and experimental Stage-2 counted repetition

- Implement typed single-expression functions `function twice(x: int): int = x * 2` and `for item in items` for typed arrays/slices in Stage-0.
- Add matching Stage-2 parser, AST, semantic and NIR source implementations for `repeat`, typed expression bodies and `for-in`. Source typecheck and bounded NIR execution were later proven; original blocker [#115](https://github.com/EMN90909/Noqeri/issues/115) was closed after heap fix, NQRI rebuild proof and representative Stage-2 runtime tests.
- Add bounded no-allocation numeric sum/checked sum, mean, count, filter and elementwise-map helpers, plus caller-owned `readText`/`writeText` file wrappers.
- Add executable Stage-0 examples and focused CI verification, including diagnostic and negative-syntax tests.
- Defer private inferred argument types, allocator-owned List literals, anonymous record literals, string interpolation, `?.`/`??`, typed `?` propagation, and full iterator/AI-framework binding syntax until semantic/backend parity is demonstrated.


### Post-tag v0.1.4: optional AI framework and registry package

- Add reverse-mode dense 2D tensor autodiff with a gradient-checked tape, softmax/cross-entropy, embedding row gathering and causal masks.
- Train a bounded single-layer causal attention + feed-forward neural language model, including deterministic byte-pair subword merges and `.nqtf` save/load.
- Add reference scalar, cache-tiled and SSE2 CPU tensor backends, exact backend selection and parity tests. No GPU acceleration claimed.
- Publish the Noqeri source package `noqeri/ai-framework@0.1.4` through the separate source-index-backed registry repository.
- No compiler grammar changes; the native C++ SDK is not automatically linked by a Noqeri import. Experimental, not production-qualified.


### Post-tag v0.1.4: lightweight neural language-model research add-on

- Add a bounded, dependency-free C++17 CPU numerical SDK (matrix multiplication,
  stable row softmax, RMS normalization and forward-only causal attention).
- Add a miniature trainable character-level neural next-token model with safe,
  versioned offline model persistence, reproducible seeded generation and
  `noqeri ai lm train/generate` commands.
- Extend deterministic and rejection-path tests and package as unique, SHA-qualified
  v0.1.4 add-on assets; the original v0.1.4 tag and old binaries are unchanged.
- Scope: **not** full LLM pretraining, transformer autodiff or GPU acceleration.

## 0.1.4 — 2026-10-26 (experimental developer preview)

- Align CMake, compiler/language version constants and project manifests with 0.1.4.
- Add standalone native Noqeri web executable bundling (C++17 bootstrap), layout slots, parameterized routes, server-side byte-length validation and end-to-end tests.
- Add bounded concurrent HTTP ingestion, optional Basic access control, secure-cookie switch, structured status logging, and typed SQLite query scalars; still localhost-only and experimental.
- Add WebSocket frame qualification, optional SQL driver inspection, NoeSQL-first backend integration carried forward from 0.1.3.
- Add scoped GPL-3.0-only toolchain / Apache-2.0 first-party library distribution policy, dual license texts and qualified prerelease workflow.
- **Not yet complete:** Stage-2 typed NIR web lowering, production TLS/authz/identity lifecycle, real native NoeSQL session ABI provider, multi-backend transaction testing, WebAssembly DOM bridge and cross-platform production certification.
- See [v0.1.4 qualification and release limitations](Doc/V0_1_4_RELEASE.md).


## 0.1.3-development — 2026-10-23 (version alignment, not a stable release)

- Reset the active C++ compiler, language API, project metadata, and release-report version declarations to 0.1.3 at the user's request. The trusted Stage-1 compiler source and bytecode remain pinned to the historical 0.7.0 bootstrap artifact pending an independently reproducible trust rotation.
- Historical changelog entries, Git commits, and published immutable registry packages retain their original versions. This is a deliberate SemVer downgrade from the previous 0.7.0 development line, **not** an assertion of feature removal or backward compatibility.
- PGAS 0.1 preview was merged; secure multi-host, RDMA, compiler attributes, remote job execution, and crash recovery remain separately qualified.


## 0.7.0-development — 2026-10-18 (not yet released)

- Added portable NQON (`.nqon`) with a standalone parser/serializer, validation, comments, JSON conversion and canonical `project.nqon` manifests; legacy `project.noqeri` remains readable during migration.
- Simplified `noqeri new`: generated projects now expose only `name` and `version` in `project.nqon`, while the compiler supplies conventional defaults, and the starter source begins directly with `print(...)`.
- Added an explicit beginner-syntax simplicity contract and a 9.7/10 internal design target. The number is not an empirical usability claim; comparative claims still require the repository usability-study evidence.

- Normalized active compiler and project version declarations to a 0.7.0 development track. This is a deliberate pre-1.0 version reset; the older 1.x changelog entries remain historical, not evidence of a production release.
- Added an initial game SDK for 3D vector math, bounded fixed-step simulation, action-button state and axis-aligned collision/ray queries, with a conformance fixture.
- Added evidence-driven game release criteria. Native executable/graphics support and end-to-end compiler qualification are **not verified**.


## 1.4.0-general-systems — 2026-09-11

- Added fixed arrays (`[T; N]`), array literals, slices (`[]T`), `slice(...)`, indexed access, and `len(...)`.
- Added organizational `module` declarations and recursive relative file imports through `import "file.noqeri"`.
- Added inferred register-value function generics such as `function identity<T>(value: T): T`.
- Added allocation-free integer status propagation through `throw` and `try`.
- Added typed sequentially-consistent atomic load, store, exchange, compare-exchange, and fence operations.
- Added explicit CPU intrinsics (`x86.pause`, `x86.rdtsc`, `x86.halt`, `compiler.fence`) and constrained one-instruction inline assembly.
- Extended NIR with stack allocation, slice, atomic, intrinsic, inline-assembly, and error-propagation operations.
- Lowered the new low-level operations directly in the freestanding x86-64 backend without introducing an OS or ABI runtime dependency.
- Added import-graph compilation to CLI and test tooling plus cross-platform regression coverage for the new features.
- Updated the language reference, grammar, production doctor, CMake tests, examples, and public site for language 1.4 / ABI v2.

## 1.3.0-systems — 2026-09-11

- Added portable-width integer types (`u8` through `u64`, `i8` through `i64`, `usize`, `isize`).
- Added pointers, address-of/dereference, pointer indexing, explicit casts, volatile access, deterministic record layout, and extern/export functions.
- Added explicit memory NIR operations and width-aware freestanding x86-64 memory lowering.
- Kept systems types general-purpose rather than introducing a kernel or OS-specific language mode.

## 1.2.0-freestanding — 2026-09-11

- Removed Linux syscall, `_start`, GNU `ld -m elf_x86_64`, and ELF-specific assembly assumptions from the native compiler path.
- Introduced the freestanding `noqeri_entry(noqeri_abi*)` entry contract and separated target assembly from platform object/link adapters.
- Made Noqeri ABI v2 the project-owned environment boundary.

## 1.0.0-production-track — 2026-09-11

- Established **noqeri** as the canonical language name.
- Changed public source files to **`.noqeri`**.
- Renamed the CLI to `noqeri`, manifest to `project.noqeri`, and lock file to `noqeri.lock`.
- Reorganized the repository around mature language-runtime responsibilities inspired by CPython.
- Moved the buildable bootstrap compiler into `Compiler/bootstrap/`.
- Added a canonical wolf/code brand asset and reused it in the README, site and editor file icons.
- Added VS Code, JetBrains/TextMate, Vim/Neovim and Sublime integration.
- Added public docs, internal architecture docs, platform ownership, release policy and stronger repository doctor checks.
