# Noqeri v0.1.6 qualification status

This is the current engineering qualification boundary for v0.1.6. A source
implementation or a Linux-only pass is not treated as cross-platform release
evidence.

## Fixed in this revision

| Area | Change | Verification |
| --- | --- | --- |
| Compiler-speed CI | Grammar test links `noqeri_rev` together with the compute runtime. | CMake target definition; GitHub Actions `compiler-speed` job |
| REV language core | Effect declarations, `uses` capabilities and typed effect calls flow through AST, type checking and NIR. | `noqeri-rev-language-core-test` |
| REV Release reliability | REV tests use always-evaluated checked operations instead of side-effecting `assert` expressions. | REV C++ test targets on Linux, Windows and macOS matrix |
| MCP stdio | Initialize metadata is v0.1.6 and the smoke test rejects responses without exactly one JSON-RPC `result` or `error`. | `tests/mcp_stdio_smoke.py` |
| Benchmark fairness | Heavy sorting uses the same insertion-sort workload in every language; deterministic workload equivalence is checked before timing. | `benchmarks/suite/verify_workload_equivalence.py` |
| Package vocabulary | Current tracked package/archive surface uses Stashes and the v0.1.6 archive default while preserving compatibility fixtures. | tracked-path/content scan and Stashes archive tests |

## Deliberately still qualified as partial

- Escaping closures and general indirect calls remain rejected with a typed
  diagnostic until a stable closure ABI, capture ownership and backend lowering
  exist together.
- Direct WASM lowering remains a checked scalar subset and fails closed for
  unsupported NIR/control-flow forms.
- Native, LLVM, portable C11 and NQRI parity is only claimed for the fixtures
  covered by their respective workflows. It is not a blanket claim for every
  language feature.
- NoeQL, PGAS/RDMA, OpenCL, Vulkan and remote-build integrations remain
  experimental unless their real-provider qualification jobs pass. Mock or
  reference-provider tests do not promote them to production status.

## Required release evidence

The v0.1.6 release gate must include the Linux, Windows and macOS REV matrix,
the compiler-speed grammar test, the MCP stdio smoke test, the benchmark
equivalence gate and the relevant backend/parity workflows. If any required
job is unavailable, the release remains unqualified rather than being inferred
from another target.
