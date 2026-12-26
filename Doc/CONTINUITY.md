# Noqeri Continuity (ROC + LSE + TIB)

Noqeri Continuity is a pure-Noqeri compiler-enforced verification subsystem built directly into the Selfhost NIR pipeline (`Compiler/selfhost/continuity*.noqeri`, `roc.noqeri`, `lse.noqeri`, `tib.noqeri`).

## Architecture

Continuity operates on canonical NIR side-tables (`NQCT1` manifest header) and executes during `check`, `compile`, and `continuity inspect`:

1. **ROC — Replayable Operation Contracts (`roc.noqeri`)**
   - Maps NIR effect categories (`nqNirEffectCall`, `nqNirFlagEffect`) to explicit capability bitmasks.
   - Verifies that observed effect capabilities in a program are authorized by its declared contract (`NQR-ROC1002` / `-975` on unauthorized capability).

2. **LSE — Live Schema Evolution (`lse.noqeri`)**
   - Computes deterministic 64-bit schema fingerprints (`nqLseComputeFingerprint`) over `NqLseField` / `NqLseSchema` definitions.
   - Checks type compatibility (`nqLseTypesCompatible`) and backward-compatible evolution rules (`nqLseVerifyEvolution`, `NQR-LSE1003` / `-976`).

3. **TIB — Trusted Isolation Boundaries (`tib.noqeri`)**
   - Validates `NqTibBoundary` isolation invariants across trusted/untrusted execution boundaries (`nqTibValidateBoundary`, `NQR-TIB1004` / `-977`).

## CLI Commands

```bash
# Run built-in Continuity self-tests (ROC, LSE, TIB)
noqeri-stage4-native continuity selftest

# Inspect and verify Continuity contracts for a Noqeri source file
noqeri-stage4-native continuity inspect path/to/program.noqeri

# Standard check includes continuity=ok
noqeri-stage4-native check path/to/program.noqeri
```
