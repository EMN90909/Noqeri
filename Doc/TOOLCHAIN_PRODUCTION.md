# Noqeri production toolchain contract

> **Current version: Noqeri v0.1.5.7 (main).** The toolchain also includes portable C and direct WebAssembly paths; the LLVM pipeline below describes the native LLVM route, not every backend. Ownership and backend parity remain feature-specific. See [current implementation status](SYNTAX_IMPLEMENTATION_STATUS.md) and [changelog](../CHANGELOG.md).

The native toolchain is one checked pipeline:

```text
source -> type checker -> Leash borrow/alias checks -> typed NIR
       -> checked NIR -> optimisation -> LLVM AOT -> Loom link
```

## Leash

Leash is compile-time ownership checking at the compiler boundary, with a
small deterministic scope ledger for host/runtime resources. Stack-backed
pointers and slice data are tracked through NIR pointer operations. A pointer
derived from a `StackAlloc` cannot be returned from a function, and zero-sized
allocations are rejected before an interpreter or AOT backend runs. Nested
scope ledgers release in reverse order and never require a tracing collector.

The source checker additionally rejects local-borrow escapes, dangling inner
scope references, and conflicting writes while a view is live. Raw pointers,
foreign calls, atomics and thread entry points remain explicit unsafe escape
hatches when the compiler cannot prove their contract.

Read-only `[]T` parameters accept a fixed array as an inferred shared borrow;
the lowering records the pointer-and-length view in NIR without adding source
lifetime syntax. Last-use liveness expires ordinary views naturally. `.borrow()`
and `.mut_borrow()` are available when an API needs the intent spelled out.
Borrow checking and allocation identity are compile-time/checked-interpreter
concerns only; release AOT output does not carry borrow tables or refcounts.

## Etch<T>

Generic calls are monomorphised before type checking and lowering. Each
concrete type binding receives a dedicated function and record layout. The
Etch pass then gives every non-external NIR function a fixed ISA symbol and
rewrites all internal calls to that symbol before LLVM sees the program. A
build therefore has no generic runtime dispatch or type-erasure branch. Use
separate builds for separate ISA distributions:

```sh
noqeri build-exe src/main.noqeri app --isa=generic -O3
noqeri build-exe src/main.noqeri app-avx2 --isa=avx2 -O3
```

## LLVM AOT and Loom

`--backend=llvm` is the unified executable backend. It emits checked C11
from typed NIR as the portable frontend bridge and immediately compiles it
with the configured LLVM/Clang executable (`NOQERI_LLVM`, or `clang`). This
keeps the interpreter, portable C and LLVM paths on one NIR contract. `--thinlto`
adds LLVM ThinLTO and uses `ld.lld` when it is available.

For the host compiler itself, CMake exposes `NOQERI_COMPILER_PROFILE`:
`balanced` keeps the platform default, `size` uses size-oriented release code,
and `speed` selects the fastest portable release profile. Generated program
optimization remains controlled independently by the Noqeri `-O` option.

`build-exe` emits an object through LLVM and hands the final link to Loom.
Loom owns section garbage collection, optional ThinLTO linker jobs and the
static-link decision. It defaults to a standalone binary; pass `--dynamic`
only when the target deliberately requires shared system libraries. The
compatibility `--backend=c` path also uses argv-based process execution; it
does not invoke a shell and accepts `NOQERI_C_COMPILER` for a selected host
compiler.

Release compilation enables function/data sections before Loom's
`--gc-sections` pass. The direct scalar LLVM emitter also attaches conservative
alias scopes to its independent validated register slots; it does not emit
noalias metadata for unknown or pointer-rich code.

Alias scopes are intentionally not inferred from slice offsets or arena
descriptors. Two views of one backing allocation remain MayAlias, including
inside loop-carried code and re-entrant calls. Etch duplicate instances are
collapsed when their NIR bodies match and rejected when same-named bodies
conflict. CPU-specific builds are host-feature gated, and ThinLTO cache paths
include the compiler/toolchain fingerprint and optimization/ISA settings.

```sh
noqeri build-exe src/main.noqeri app -O3 --thinlto
noqeri build-exe src/main.noqeri app-dynamic --dynamic
noqeri link app app-part.o runtime.o --static
```

## Build qualification

Release builds should use `BUILD_TESTING=ON`, run CTest, and run the repository
doctor. The Leash verifier, loan flow, thread-trait and checked-region tests
are mandatory compiler safety regressions. A target is not release-qualified
when its LLVM/Clang, linker, libc, or cross-architecture prerequisites are
missing; the compiler must report that missing prerequisite rather than silently
falling back to an unverified backend.
