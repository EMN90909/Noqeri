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

Nodules use `.ndl`, `nodules-v1` and `ndl-1`. The SDK contains the compiler,
NQRI runtime, standard library, package manager, build tools and Leash runtime
library when built through the distribution workflow. The cross-platform
workflow validates installed SDKs, checksums and architecture-specific assets.

## Qualification gates still required

The following are not claimed complete until their real tests run on the target
hardware or platform: full io_uring/IOCP asynchronous I/O, complete NQON/NQNX
binary zero-copy containers, all 15 Swarm kernels and numerical accuracy gates,
GPU driver qualification, multi-node Weave/Anchor recovery, cross-platform
static libc/CRT guarantees, and a stable non-prerelease GitHub release.

These gates remain explicit because a lightweight compiler should fail closed
when a backend, accelerator, model format or platform guarantee is unavailable.
