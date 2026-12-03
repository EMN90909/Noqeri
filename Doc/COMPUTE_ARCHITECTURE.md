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
