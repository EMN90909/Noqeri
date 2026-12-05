# Low-Level Control in Noqeri

Noqeri's low-level surface provides direct hardware and memory authority—explicit pointer/slice/record layout, SIMD ISA targeting, `InlineAsm` and CPU intrinsics (`x86.pause`, `x86.rdtsc`, `x86.halt`, `compiler.fence`), `extern` C FFI, arena memory (`nq_leash_arena_*`), and `musl` static linking—while pairing with **Leash** static checks so everyday Noqeri code remains safe without changing or complicating the language syntax.

---

## Process Memory Layout

```
High Addresses
+----------------------------------+
| Stack                            |  <- fixed arrays, by-value records, locals
|   | (grows down)                 |
|   v                              |
|                                  |
|   ^                              |
|   | (grows up)                   |
| Dynamic Data (Heap / Arenas)     |  <- Leash arenas (nq_leash_arena_*), aligned allocs
+----------------------------------+
| Data Segment (.data)             |  <- initialized globals & read-only constants
+----------------------------------+
| BSS Segment (.bss)               |  <- zero-initialized static state
+----------------------------------+
| Text Segment (.text)             |  <- compiled machine code (Etch<T> / LLVM / C)
+----------------------------------+
| Reserved                         |
+----------------------------------+
Low Addresses
```

Standalone compute programs keep `.data`/`.bss`/heap initialization lazy—avoiding hidden GC pauses or startup heap faults and reaching **`384 KB`** peak RSS with `build-exe` (`musl` static linking).

---

## Core Low-Level Capabilities

1. **Memory & Arena Control**
   - Stack allocations, slices (`[]T`), raw pointers (`*T`, `*volatile T`), and by-value `record` types without GC pauses.
   - Explicit zero-GC bump arenas via `noqeri_leash_runtime` (`nq_leash_arena_create`, `nq_leash_arena_alloc`, `nq_leash_arena_used`, `nq_leash_arena_reset`, `nq_leash_arena_destroy`) and 64-byte aligned buffers (`nq_compute_aligned_alloc`, `nq_compute_aligned_free`).
2. **SIMD & Target ISA Control**
   - Compile-time vector targeting via `--isa=<profile>`: `sse2`, `sse4.2`, `avx2` (`+fma`), `avx512`, `avx10`, `neon`, `sve`, `sve2`, `rvv`.
   - Runtime host feature discovery via `hostSupportsIsa` (compiler/AOT driver) and `nq_compute_cpu_features()` (`noqeri/compute_runtime.h`) so dispatchers select matching kernels safely.
3. **Inline Assembly, CPU Intrinsics & `extern` Interop**
   - Hardware primitives inside `unsafe { ... }` blocks: `intrinsic("x86.pause")`, `intrinsic("x86.rdtsc")`, `intrinsic("x86.halt")`, `intrinsic("compiler.fence")`, and `asm("...")`.
   - Direct C ABI bindings via `extern function ...` checked against registered SDK providers (`NQR-C8212` signature verification).
4. **Linking & Binary Control (Loom + LLVM / C)**
   - Optimization levels (`-O0`..`-O3`, `-Os`, `-Oz`), `--thinlto` (`ld.lld`), `-ffunction-sections -fdata-sections`, `-Wl,--gc-sections -Wl,--as-needed -Wl,--strip-debug`, `--static` / `--dynamic`, and `--libc=musl` / `--libc=glibc`.

---

## Where Low-Level Power Shines vs. Where It Bites

- **Best uses:** Tight numeric/matrix/image kernels, custom parsers (NQSV/NQON/binary), arena allocators, timing/synchronization primitives, and C/OS/runtime interop.
- **Main trade-offs:** `asm(...)`, raw pointer arithmetic, and `extern` calls bypass Leash's static safety proofs; architecture-specific assembly adds portability and maintenance cost across ISAs.
- **Discipline:** Keep `unsafe` blocks small, wrap them behind safe Noqeri functions, and pair every low-level primitive with positive and negative tests (see [`Doc/LEASH_SECURITY.md`](LEASH_SECURITY.md)).
