# Noqeri compute compilation foundation

Noqeri's compiler now exposes a small numerical compilation layer without
embedding a neural-network framework.

* Etch continues to specialize monomorphized NIR functions for a selected
  ISA. `compute::HardwareCapabilities` provides the same capability vocabulary
  to external numerical frontends.
* Leash remains the owner of lifetimes and arenas. Compute buffers use the
  `compute_runtime.h` aligned-allocation ABI and must be owned by the caller or
  an external execution runtime.
* NIR carries validated `compute::ComputeKernel` values. The validator checks
  value identity, operation arity, precision and workgroup bounds before a
  backend is selected.
* Swarm remains a general optimizer/backend concern: vectorization, FMA,
  tiling and loop passes are available to ordinary numerical loops and are not
  tied to model graphs.
* Spark emits bounded FP32 elementwise WGSL kernels (entry point `nq_kernel_<name>`). A dispatcher must supply correctly sized, distinct input and output bindings. Shader-side guards prevent indexing past the declared tensor or any bound buffer; they are not a substitute for host validation.
* The reference `compute::CpuExecutor` executes floating-point constants, conversions, add, multiply, FMA and axis reductions over row-major host tensors. It validates input lengths and commits the result only on success. This is a reference executor, not a native SIMD backend.
* Spark currently emits bounded WGSL compute kernels. PTX, AMDGPU, SPIR-V and
  Metal are explicit target contracts and fail closed until their toolchain
  providers are installed and qualified.
* Core Compute provides CPU feature detection, aligned allocation, bounded
  parallel-for execution, completion events and monotonic profiling time.
* Loom accepts `--release`, `--target native`, `--thinlto`, and `--embed=<file>`.
  Embedded assets are emitted as bounded linker data symbols; model loading and
  graph execution remain responsibilities of NQNX, Flint, Stride or Ember.

The precision layer defines storage and rounding semantics for f64, f32, f16,
bf16, FP8 E4M3/E5M2, i64/i32/i16/i8 and packed i4. Four-bit values are never
pretended to be native host arithmetic; they are explicitly packed storage.

Finite overflow saturates for F16, BF16 and FP8. NaN is canonicalized; infinity is preserved except for finite-only E4M3 (saturates). Conversion uses nearest-even directly from binary64. Integer conversion rounds ties away from zero, saturates before casting, and maps NaN to zero. Unsupported memory/control operations fail validation until a memory region and effect contract exists. Scalar reductions use shape `[1]`.

Loom's `noqeri/embedded_assets.h` describes the generated C ABI for named assets. Both C compatibility and the LLVM C bridge support lookup; duplicate basenames are rejected. Binary object embedding, general native source-to-Compute lowering and physical GPU execution remain outstanding.

Core Compute uses a persistent bounded pool (up to 31 background workers plus the calling thread). Nested and contended submissions run synchronously on their callers rather than deadlocking the pool. Callback exceptions are contained and return a nonzero result; partial callback effects are not rolled back. Events are reference-counted: retain before sharing an owned event with another thread and release every reference. The portable SDK profile builds and installs the Compute ABI and executes its foundation regression gate before packaging.

### Explicit source lowering

`noqeri compute-run file.noqeri function elements csv...` lifts a pure, typed scalar `float` function to an elementwise f64 Compute kernel and runs it over one row-major CSV tensor per parameter. `noqeri compute-wgsl file.noqeri function elements output.wgsl` explicitly selects f32 and emits Spark WGSL. Float parameters, local bindings, float constants, addition and multiplication with a single terminal return are supported. Calls, branches, pointer access, side effects and unsupported arithmetic are rejected rather than approximated. This path consumes the checked typed NIR after ordinary frontend compilation; it does not silently offload ordinary `build-exe` code.
