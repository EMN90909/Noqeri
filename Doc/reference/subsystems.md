# Core Compiler & Runtime Subsystems: Leash, Loom, NIR, Etch, Swarm & Spark (v0.1.6)

Noqeri's compiler and runtime architecture is built around six named subsystems—**Leash**, **Loom**, **NIR**, **Etch**, **Swarm**, and **Spark**—each with explicit contracts, zero hidden garbage collection, and clear safety boundaries.

```text
  .noqeri source
       │
       ▼
  Type Checker & Generics ──► Etch (compile-time monomorphization & ISA specialization)
       │
       ▼
  Leash Ownership & Alias ──► LexicalLoanChecker, AliasMutabilityChecker, SendSyncChecker
       │
       ▼
  NIR (Noqeri IR)         ──► CheckedIrEvaluator, LeashVerifier, Optimizer (-O0..-Oz)
       │
       ├──► Loom (static single-binary linker, --static, --thinlto, --libc=musl)
       ├──► Swarm (multi-core worker pool, nq_swarm_dispatch, nq_compute_parallel_for)
       └──► Spark (GPU/WGSL compute kernel lowering via noqeri compute-wgsl / shader)
```

Inspect active capabilities on your host at any time with:

```sh
noqeri toolchain
noqeri targets
```

---

## 1. Leash (Compile-Time Ownership, Borrowing & Deterministic Arenas)

**Leash** enforces spatial and temporal memory safety at compile time with **zero runtime borrow-table or reference-counting overhead** in release builds.

### Compile-Time Verification Layers
- **`LexicalLoanChecker`** (`Include/noqeri/loan_checker.hpp`): Non-lexical lifetime tracking that expires borrows at their **last actual use**, enabling mutation after readers finish.
- **`AliasMutabilityChecker`** (`Include/noqeri/toolchain.hpp`): Enforces XOR aliasing—either multiple shared immutable borrows (`[]T`) or one exclusive mutable borrow (`[]mut T`).
- **`SendSyncChecker`** (`Include/noqeri/toolchain.hpp`, `thread_traits.hpp`): Structural thread-safety eligibility checks preventing non-sendable or aliased state from escaping across threads.
- **`LeashVerifier`** (`Include/noqeri/toolchain.hpp`): Backend-independent NIR proof layer verifying stack provenance so stack-backed pointers/slices cannot escape function returns (`NQR-L5402`).

### Deterministic Arena Runtime (`Runtime/native/leash_runtime.cpp`)
`Include/noqeri/leash_runtime.h` provides a zero-GC, 64-byte-aligned bump-pointer arena and thread-pinning bridge:
- `nq_leash_arena_create(region_bytes)` / `nq_leash_arena_alloc(arena, bytes, alignment)`
- `nq_leash_arena_mark(arena)` / `nq_leash_arena_rewind(arena, mark)` / `nq_leash_arena_reset(arena)` / `nq_leash_arena_destroy(arena)`
- `nq_leash_arena_snapshot(arena, dst, &inout_bytes)` — preserves alignment gaps so offset-based pointers remain stable.
- `nq_leash_pin_current_thread(core_id)` & `nq_leash_lane_create(core_id, arena)` — explicit thread pinning without hidden schedulers.
- `nq_leash_async_read(fd, offset, buffer, bytes, callback, context)` — bounded positioned read.

> **Safety Boundary:** Raw pointers (`*T`, `*volatile T`), C `extern` FFI, and `asm(...)` step outside Leash's static proof and belong inside `unsafe { ... }` blocks. See [Leash Security Model](../LEASH_SECURITY.md).

---

## 2. NIR (Noqeri Intermediate Representation)

**NIR** (`Include/noqeri/nir.hpp`, `Compiler/nir.cpp`, `Compiler/nir_analysis.cpp`) is Noqeri's typed, SSA-oriented intermediate representation shared across the reference interpreter, LLVM AOT, Portable C11, WASM, and NQRI backends.

### Key Characteristics
- **Explicit Safety Opcodes:** `NirOp::CheckNonNull` and `NirOp::CheckBounds` are first-class NIR instructions, allowing the optimizer to prove and eliminate redundant checks without weakening language semantics.
- **Systems & Memory Primitives:** `AddressOf`, `LoadMemory`, `StoreMemory`, `PtrOffset`, `StackAlloc`, `MakeSlice`, `SliceData`, `SliceLen`, `AtomicLoad`, `AtomicStore`, `AtomicExchange`, `AtomicCompareExchange`, `AtomicFence`, `Intrinsic`, and `InlineAsm`.
- **Error & Control Flow:** `Try`, `Throw`, `Jump`, `JumpIfFalse`, `Return`, and `NirBasicBlock` CFG reconstruction (`NirAnalyzer::rebuildControlFlow`).
- **Pre-Lowering Validation:** `CheckedIrEvaluator` validates NIR invariants before backend code generation.

Inspect NIR directly for any `.noqeri` file:

```sh
noqeri nir app.noqeri -O2
```

---

## 3. Etch (Compile-Time Monomorphization & ISA Specialization)

**Etch** (`EtchSpecializer` in `Include/noqeri/toolchain.hpp`, `Compiler/generics.cpp`) performs **compile-time generic monomorphization and target ISA specialization** so there is **no runtime generic or ISA dispatch overhead**.

### How Etch Works
- Generic records (`Cell<T>`, `Map<K,V>`, `Deque<T>`) and generic functions are monomorphized into concrete `EtchInstance` symbols (`function`, `typeArguments`, `Isa`, `symbol`).
- `NirFunction::etchVariant` records the concrete variant in the symbol identity at compile time.
- Duplicate Etch bodies are deduplicated; conflicting specializations or host ISA mismatches fail closed (unless cross-target callers explicitly opt in with `NOQERI_ASSUME_ISA=1`).
- Supported ISA profiles: `Generic`, `SSE2`, `SSE42`, `AVX2`, `AVX512`, `AVX10`, `NEON`, `SVE`, `SVE2`, `RVV`, `CUDA`.

```sh
noqeri build-exe app.noqeri app --isa=avx2 --release
```

---

## 4. Loom (Static Single-Binary Linker & Packaging)

**Loom** (`LoomLinker` in `Compiler/toolchain.cpp`, `Compiler/linker.cpp`) is Noqeri's static-by-default executable linker and dead-code stripping pipeline.

### Capabilities
- **Default for `noqeri build-exe`:** Produces standalone binaries with `--gc-sections`, dead-symbol stripping, and optional `--thinlto`.
- **Explicit Linking:** Invoke directly with `noqeri link <output> <object...> --static`.
- **Ultra-Low RSS `musl` Mode (Linux):** Passing `--libc=musl` with `--release` strips unwind tables and dead sections, achieving a ~384 KB standalone peak RSS floor.
- **Asset Embedding & Custom Layouts:** Supports `--embed=<file>`, `--linker-script=<path>`, `--map=<path>`, and `--visibility=hidden`.

```sh
noqeri build-exe app.noqeri app --release --static
noqeri build-exe app.noqeri app --release --libc=musl
```

---

## 5. Swarm (Multi-Core Worker Pool & Parallel Execution)

**Swarm** (`Runtime/native/compute_runtime.cpp`, `Include/noqeri/compute_runtime.h`) provides Noqeri's native parallel-for worker pool, synchronization events, and cache-blocked/tiled compute primitives.

### Runtime & Host Bridge APIs
- **Parallel Execution:** `nq_compute_parallel_for(begin, end, grain, fn, context)` and the portable host bridge `nq_swarm_dispatch(begin, end, grain, context)` invoking `nq_swarm_worker(begin, end, context)` (joins before returning).
- **Thread Identity & Events:** `nq_swarm_thread_token()` returns a unique lifetime token per participating native thread; `nq_compute_event_create/signal/wait/retain/destroy` manage cross-thread synchronization.
- **Cache-Aligned Allocation & High-Speed Kernels:** `nq_compute_aligned_alloc`, `nq_compute_gemm_f32/f64/bf16_f32/f16_f32`, batched GEMM, and fused activations (`NQ_ACT_RELU`, `NQ_ACT_GELU`, `NQ_ACT_SILU`).
- **Bandwidth & Scheduling Model:** Designed around `Weave` (loop/pass fusion), `Anchor` (contiguous cache-aligned layouts), `Gaze` (skipping cold work), and `Tide` (pacing worker/IO flow).

> **Safety Boundary:** `nq_swarm_dispatch` is an explicit `unsafe` host boundary—callers must ensure disjoint work ranges and synchronized shared state. See [Swarm Host Bridge](../SWARM_HOST_BRIDGE.md) and [Leash Security Model](../LEASH_SECURITY.md).

---

## 6. Spark (GPU & WebGPU WGSL Compute Lowering)

**Spark** (`noe::spark::Backend` in `Compiler/gpu_backend.cpp`, `Include/noqeri/gpu_backend.hpp`, `Include/noqeri/compute.hpp`) lowers validated pure floating-point `ComputeKernel` graphs into **WebGPU WGSL** compute shaders.

### Capabilities & Limits
- **Compute Kernel Lifting:** `noqeri compute-wgsl <file> <function> <elements> <out.wgsl>` lifts pure float code to Spark `f32` WGSL; `noqeri compute-run` executes reference `f64` kernels on CPU (`noe::compute::CpuExecutor`).
- **General Shader Emission:** `noqeri shader <file> <out.wgsl> --stage=compute|fragment|vertex` emits WebGPU WGSL shaders (`Compiler/shader_backend.cpp`).
- **Strict Baseline WebGPU Bounds:** Enforces `f32` precision, workgroup size `<= 256`, storage bindings `<= 7`, 1D tensor bounds (`<= 128 MB / sizeof(float)`), finite constants, and bounds-checked `gid.x` indexing (`arrayLength` guards on every buffer).
- **Supported Spark Ops:** `Add`, `Multiply`, `Fma`, `Constant`, `Convert` across uniform tensor shapes.

```sh
noqeri compute-wgsl kernel.noqeri vec_add 1024 out.wgsl
noqeri compute-run kernel.noqeri vec_add 1024 input_a.csv input_b.csv
noqeri shader shader.noqeri frag.wgsl --stage=fragment
```

See [GPU Shader v3](../GPU_SHADER_V3.md) and [GPU OS Rendering](../architecture/GPU_OS_RENDERING.md) for graphics and GPU firmware details.
