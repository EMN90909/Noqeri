# Noqeri Compiler Master Spec v2 — implementation status

This document records what is implemented in the repository and what remains a
qualification gate. It intentionally does not describe an unbuilt feature as
production-ready.

## Active pipeline

`.noqeri` source is checked by the C++ bootstrap frontend, lowered to checked
NIR, passed through Leash ownership/alias validation, optimized, emitted by the
unified LLVM AOT path and linked by Loom. `build-exe` uses static linking by
default; `--dynamic` remains an explicit escape hatch. ThinLTO and per-ISA
Etch selection are available in the toolchain options.

## Runtime foundations now in-tree

- `Include/noqeri/leash_runtime.h` and `Runtime/native/leash_runtime.cpp`
  provide a zero-GC, mmap-backed bump arena with 64-byte alignment, bounded
  marks/rewind, reset, contiguous snapshots and per-lane thread affinity.
- Positioned reads have a checked callback contract. Linux uses `pread`; the
  API is deliberately synchronous until a platform-specific io_uring/IOCP
  adapter is enabled, so it never silently spawns a worker or loses errors.
- The runtime is a separate static `noqeri_leash_runtime` target. Applications
  that do not import it do not link it.
- `scripts/verify_no_gc_symbols.sh` is a release/test gate for collector and
  refcount entry points.

## Package and SDK contract

Stashes use `.stash`, `stashes-v1` and `stash-1`. The SDK contains the compiler,
NQRI runtime, standard library, package manager, build tools and Leash runtime
library when built through the distribution workflow. The cross-platform
workflow validates installed SDKs, checksums and architecture-specific assets.

## Release-gated foundations

- **SDK release:** `scripts/release/build-sdk.sh` builds the compiler, NQRI VM,
  native web compiler and package manager into one staged SDK, checks CPU-only
  linkage and scans all shipped executables for collector symbols.
- **Web/registry:** Noqeriweb consumes the authenticated `stashes-v1`/`.stash-1`
  index and only exposes release files whose names, origin and GitHub digest
  have been verified.

## Deliberate boundaries

Etch, Leash, aliasing and Send/Sync are compiler gates rather than runtime
services: a selected ISA is encoded in NIR symbols, stack-derived storage is
tracked through local bindings and call/return edges, and thread boundaries
must carry structurally eligible Send/Sync types in `--safe` mode. CUDA dispatch
uses `nvcc` when installed and fails closed with a diagnostic when it is
unavailable; this host does not ship a CUDA compiler.

The fifteen Swarm pillars, asynchronous io_uring/IOCP transport and GPU loaders
remain independently testable workstreams. F1 NQON parsing, F2 bit-packed reads
and G1 NQNX framing are now implemented in `Include/noqeri/nqnx.hpp` and
`Runtime/nqnx.mjs`; Tide, Anchor, Weave and Dynamic Precision have reserved
section kinds and flags on that stable layout. They
must not be represented as production-complete merely because a header or
experimental kernel exists. Each workstream is required to add a correctness
test and a benchmark gate before it is enabled by the default SDK profile.

The default CPU path has no tracing collector, no package install hooks and no
runtime dependency on Node.js. Optional network support in the native package
manager is still supplied by libcurl when available; offline pack/install and
all compiler/build commands remain usable without it.

## Qualification gates still required

The following are not claimed complete until their real tests run on the target
hardware or platform: full io_uring/IOCP asynchronous I/O, all 15 Swarm kernels
and numerical accuracy gates,
GPU driver qualification, multi-node Weave/Anchor recovery, cross-platform
static libc/CRT guarantees, and a stable non-prerelease GitHub release.

These gates remain explicit because a lightweight compiler should fail closed
when a backend, accelerator, model format or platform guarantee is unavailable.

The §11 local benchmark gate is `benchmarks/suite/median_gate.py`. It performs
two warmups and five timed runs, blocks regressions above 2%, and records the
historical modulo/matrix medians plus the matrix D1 target. This host records
LLVM AOT and CUDA as untested because `clang` and `nvcc` are unavailable.

## §8 kernel dependency tracker

The CPU numerical kernel workstream is tracked in dependency order:

| Workstream | Status | Boundary |
|---|---|---|
| SIMD Swarming dense kernels | Implemented; local correctness passed | AVX2/FMA, SSE2 and AArch64 NEON paths are covered by target availability; cross-ISA speed remains unmeasured |
| Cache-Aware Tiling | Implemented; local correctness passed | 64×64×64 blocking with edge-safe 4×4 `f64` and 4×8 `f32` microkernels; D1 still requires §11 benchmark evidence |
| Sparse CSR | Implemented; local correctness passed | Sparse traversal is available in the native C++ framework; dense inputs deliberately fall back to the dense kernels |
| Tide / Anchor / Weave / Dynamic Precision | Reserved NQNX sections only | No streaming, identity, relationship or precision runtime logic is implied |

NQNX's FNV-1a-64 field is a corruption-detection checksum only. It is not a
cryptographic signature and must not be reused for Stashes authentication.
