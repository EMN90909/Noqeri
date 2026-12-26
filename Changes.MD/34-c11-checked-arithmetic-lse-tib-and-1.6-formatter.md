# 34. C11 UB-Free Checked Arithmetic, Multi-Digit LSE, Per-Param TIB, and Noqeri 1.6 Formatter

## Summary

1. **Portable C11 Backend Correctness (`Compiler/selfhost/c_emitter.noqeri`)**:
   - Eliminated silent `nqNirOverflowCheck()` no-op and signed-overflow Undefined Behavior.
   - Emits portable `uint64_t` two's-complement checked helpers (`nq_chk_add`, `nq_chk_sub`, `nq_chk_mul`, `nq_chk_div`, `nq_chk_mod`, `nq_chk_neg`) trapping on signed overflow, `INT64_MIN / -1`, `INT64_MIN` negation, and division/modulo by zero.
   - Uses `uint64_t` wrapping arithmetic when `nqNirFlagChecked()` is unset.

2. **LSE Scalability & Multi-Digit Versions (`Compiler/selfhost/lse.noqeri`)**:
   - Supports multi-digit version suffixes (`V1`..`V9999+`, e.g., `LedgerV9` -> `LedgerV12`).
   - Scaled capacity to `64` schemas x `32` fields (`2048` fields) with fail-closed `-976` (`NQR-LSE1003`) on overflow.

3. **TIB Per-Parameter Ownership (`Compiler/selfhost/tib.noqeri`)**:
   - Counts pointer/slice parameters and `@tib(own=...)` ownership tokens independently, rejecting signatures where `ownCount < ptrParamCount` (`NQR-TIB1004` / `-977`).
   - Qualified with a real compiled C library (`tib_sum`) linked against a Noqeri caller.

4. **Noqeri 1.6 Canonical Formatter (`Compiler/selfhost/formatter.noqeri`, `native_pipeline.noqeri`, `selfhost_native_rt.c`)**:
   - Implemented `nqFormatSource()` in pure Noqeri: 4-space brace indentation, optional trailing `;` stripping, blank-line collapsing, comment & string preservation, and canonical keyword normalization (`fn` -> `function`, `struct` -> `record`).
   - Wired `noqeri fmt [--check] <file.noqeri>` (`baseMode == 14`) into the native CLI and verified `fmt(fmt(src)) == fmt(src)` idempotence plus semantic preservation.
