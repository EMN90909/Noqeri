# 40 — Unified Diagnostic Catalog, Direct LLVM `__entry` Atomic Lowering, and Benchmark CLI Flags

## Summary
- **Single Canonical Noqeri-Native Diagnostic Catalog**:
  - Added [`Compiler/selfhost/diagnostic_catalog.noqeri`](../Compiler/selfhost/diagnostic_catalog.noqeri) defining all 65 `NQR-*` diagnostic entries (ID, severity, phase, title, message, and help text), plus `nqDiagNormalizeCode` (`NOE-*` / `RIC-*` -> `NQR-*`) and `nqDiagLookup`.
  - Added [`scripts/sync_diagnostic_catalog.py`](../scripts/sync_diagnostic_catalog.py) to generate both `Compiler/selfhost/diagnostic_catalog.noqeri` and [`Include/noqeri/diagnostic_catalog.inc`](../Include/noqeri/diagnostic_catalog.inc) from a single source of truth (`--check` verifies zero duplicate IDs and exact parity).
  - Replaced local diagnostic tables in [`Compiler/core.cpp`](../Compiler/core.cpp) (`kDiagnosticHelp`) and [`Compiler/bootstrap/cli_host.cpp`](../Compiler/bootstrap/cli_host.cpp) (`kTable`) with `#include "noqeri/diagnostic_catalog.inc"` while keeping the C++ Stage-0 compiler as a thin bootstrap compatibility layer.
  - Wired `diagnostic_catalog.noqeri` into [`Compiler/selfhost/native-codegen-sources.txt`](../Compiler/selfhost/native-codegen-sources.txt) and [`Compiler/selfhost/cli_pure.noqeri`](../Compiler/selfhost/cli_pure.noqeri) so `noqeri-stage4-native explain` produces byte-for-byte identical `text`, `json`, and `nqon` output to Stage-0.
- **Direct LLVM `__entry` Atomic Lowering (`NQR-K5204` Fix)**:
  - Updated [`Include/noqeri/direct_llvm.hpp`](../Include/noqeri/direct_llvm.hpp) to include `NirOp::AddressOf` during local variable collection and lower `NirOp::AtomicLoad`, `NirOp::AtomicStore`, `NirOp::AtomicExchange`, and `NirOp::AtomicFence` to LLVM `load atomic`, `store atomic`, `atomicrmw xchg`, and `fence seq_cst`.
  - Added [`tests/direct_llvm_entry_regression.sh`](../tests/direct_llvm_entry_regression.sh) covering Direct LLVM AOT (`tests/native_named_local_promotion.noqeri`), Stage-0 NIR, and Selfhost NIR.
- **Selfhost & SHLite Benchmark CLI Flag Parity**:
  - Updated [`Compiler/selfhost/cli_pure.noqeri`](../Compiler/selfhost/cli_pure.noqeri) and [`Compiler/selfhost/shlite_cli.noqeri`](../Compiler/selfhost/shlite_cli.noqeri) to accept `--freestanding`, `--static`, and `--rev` flags cleanly.
- **Diagnostic Contract & Parity Tests**:
  - Extended [`tests/diagnostic_ids.py`](../tests/diagnostic_ids.py) to run `sync_diagnostic_catalog.py --check`, reject reintroduced if/else ladders or duplicate tables, and verify Stage-0 vs Selfhost `explain` parity, `NOE-`/`RIC-` normalization, and unknown-code fallback.
