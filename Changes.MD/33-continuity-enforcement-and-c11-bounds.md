# 33. Continuity Enforcement (ROC/REV Taxonomy, Call-Graph Closure, LSE & TIB Source Verification) & C11 Bounds Traps

## Summary

1. **Shared Typed Effect Taxonomy (`continuity.noqeri`, `rev.noqeri`, `roc.noqeri`)**:
   - Fixed the numerical effect-category mismatch between `nqRevClassifyCall()` and `nqRocCapForEffectCategory()` by introducing shared `nqEffectCat*` constants in `continuity.noqeri`.
   - Added `nqContCapStdout()` (`0x800`) and `nqContCapUnknown()` (`0x1000`); unknown/unrecognized effects fail closed as `Unknown` and are rejected under explicit contracts.

2. **ROC Interprocedural Closure & Source Contracts (`roc.noqeri`)**:
   - Added `nqRocParseSourceContract` for `// @roc(caps=...)` source contracts.
   - Added fixed-point interprocedural call-graph capability closure across functions (including recursive/SCC call chains) in `nqRocObserveProgramCaps`.

3. **LSE Source Schema Discovery & Evolution (`lse.noqeri`)**:
   - Added `nqLseVerifySourceSchemas` to discover versioned `record <Name>V<N> { ... }` declarations and `// @lse(migrate=true)` markers directly from `.noqeri` source and enforce `nqLseVerifyEvolution` (`NQR-LSE1003` / `-976`).

4. **TIB Source Foreign Boundary Verification (`tib.noqeri`)**:
   - Added `nqTibVerifySourceBoundaries` to scan `extern` C ABI declarations, reject variadic foreign signatures and unannotated pointer/slice parameters (`NQR-TIB1004` / `-977`), and propagate foreign capabilities into ROC.

5. **Portable C11 Emitter (`c_emitter.noqeri`)**:
   - Replaced no-op handling of `nqNirBoundsCheck()` with real runtime `uint64_t` bounds checks calling `abort()`.
   - Added fail-closed `-963` rejection for unsupported NIR opcodes.

6. **CLI, Diagnostics & Tests (`selfhost_native_rt.c`, `Doc/CONTINUITY.md`, `tests/continuity/continuity_test.sh`)**:
   - Added `continuity check|inspect|verify|explain|selftest` with `--json` support and actionable `NQR-ROC1002` / `NQR-LSE1003` / `NQR-TIB1004` hints.
   - Added positive/negative real-source `.noqeri` regression tests in `tests/continuity/continuity_test.sh`.
