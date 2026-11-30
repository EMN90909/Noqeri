# Dense, tiled and sparse CPU kernels

This workstream is deliberately implemented in dependency order:

1. **SIMD swarming kernels** provide dense microkernels with independent
   accumulators. x86-64 uses runtime-gated AVX2/FMA and an SSE2 fallback;
   AArch64 uses NEON when compiled for that target. Unsupported targets fail
   closed for an explicit `Backend::Simd` request.
2. **Cache-aware tiling** provides a portable 64×64×64 blocked path with
   4×4 `f64` and 4×8 `f32` edge-safe microkernels. It is the fallback used by
   dense and reduced-precision paths when the preferred SIMD ISA is absent.
3. **Sparse CSR** stores sorted, coalesced rows through
   `sparse_from_triplets()` and traverses only nonzero rows. At 25% density or
   above it converts to dense and delegates to the dense SIMD/tiled kernel;
   sparse therefore never becomes a second, divergent dense implementation.

## Public API

```cpp
#include <noqeri/ai_framework.hpp>
using namespace noqeri_ai::framework;

auto csr = sparse_from_triplets(4, 3, {{0, 0, 2.0}, {2, 1, 4.0}});
Matrix result = sparse_gemm(csr, dense_rhs, Backend::Tiled);
```

The API validates dimensions, finite values, CSR monotonicity, sorted column
indices and the existing bounded matrix budgets. Duplicate triplets are
coalesced; exact zeroes are omitted.

## Evidence status

| Workstream | Status | Evidence |
|---|---|---|
| Dense SIMD swarming | Implemented and locally tested | `tests/cpp/ai_swarm_kernels_test.cpp` |
| Cache-aware tiling | Implemented and locally tested | irregular edge dimensions and FP32 path |
| Sparse CSR fallback | Implemented and locally tested | sparse path plus dense fallback test |
| Cross-ISA performance | Unmeasured here | requires the clang CI runner and target hardware |
| Matrix D1 ≥20% improvement | Not claimed yet | §11 five-run median gate must pass |

Correctness parity does not establish a speedup claim. The benchmark gate is
the authority for the matrix regression threshold and D1 target.
