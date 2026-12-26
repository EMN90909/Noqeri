# 32. P1 Leash CFG Dataflow, Swarm Affine Proof, REV Crypto Hardening, and Noqeri Continuity

## Summary

1. **P1 Leash (`Compiler/selfhost/leash.noqeri`)**:
   - Upgraded from 64-symbol target snapshots to a true basic-block CFG fixed-point worklist dataflow verifier (`256` blocks x `256` symbols `blkInState`, `workQ[1024]`, `nqLeashJoinState`).
   - Fail-closed `-944` on capacity overflow, `-942` on stack escape, `-941`/`-943` on ownership/borrow violations.

2. **P1 Swarm (`Compiler/selfhost/swarm.noqeri`)**:
   - Upgraded `nqSwarmAnalyzeFunction` with formal bounded affine stride/step (`1 <= |stride| <= 65536`, `1 <= |step| <= 65536`), overflow safety checks, and `StackAlloc` / same-index multi-alias disjointness proof.

3. **P1 REV (`Compiler/selfhost/rev.noqeri`)**:
   - Added `nqRevCheckKeyNonce` for key/nonce misuse checks.
   - Added RFC 4231 Test Case 2 HMAC-SHA256 known-answer test (KAT), exhaustive 91-byte bit-flip fuzzing, and 0..90-byte truncation fuzzing in `nqRevSelfTest()`.

4. **Noqeri Continuity (`Compiler/selfhost/continuity*.noqeri`, `roc.noqeri`, `lse.noqeri`, `tib.noqeri`)**:
   - Added pure-Noqeri NIR side-table Continuity verification covering Replayable Operation Contracts (ROC, `-975` / `NQR-ROC1002`), Live Schema Evolution (LSE, `-976` / `NQR-LSE1003`), and Trusted Isolation Boundaries (TIB, `-977` / `NQR-TIB1004`).
   - Integrated into `native_pipeline.noqeri` (`check`, `continuity selftest`, `continuity inspect`) and `Runtime/native/selfhost_native_rt.c`.
   - Added documentation in `Doc/CONTINUITY.md` and regression tests in `tests/continuity/continuity_test.sh`.

5. **C++ / C11 Retirement Status**:
   - Selfhost NIR (`noqeri-stage4-native`) remains the default compiler; C11 CI workflows (`portable-native-c.yml`, `portable-native-x86-32.yml`, `tests/portable_abi_registry.py`) still invoke `build-portable/noqeri emit-c`, so `Compiler/portable_c_backend.cpp` and C++ Stage-0 oracle files are retained until those gates migrate.
