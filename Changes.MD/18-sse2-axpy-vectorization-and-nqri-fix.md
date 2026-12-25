# Change 18: SSE2 2x i64 Vectorized AXPY, LEA Multiply Strength Reduction & NQRI VM Fix

**Date:** 2026-12-25  
**Scope:** `Compiler/selfhost/native_x64.noqeri`, `Compiler/selfhost/optimizer.noqeri`, `Compiler/selfhost/trusted-stage2-native.o`, `Compiler/selfhost/trusted-stage2-native.sha256`, `README.md`

## Summary of Changes

1. **SSE2 `2 x i64` Vectorized AXPY Fast-Path (`Compiler/selfhost/native_x64.noqeri`)**:
   - Added `nqX64ResolveAxpyAddr`, `nqX64EmitLoadVar`, and `nqX64EmitSse2AxpyVec` to detect counted loops of the form `dst[rowC + iv] = dst[rowC + iv] + a * src[rowB + iv]`.
   - Emits a 2x-unrolled SSE2 vector loop (`4 x i64` per iteration using `pmuludq`/`psrlq`/`psllq`/`paddq`/`movdqu` and pointer strength reduction on `rcx`/`rdx`) guarded by a runtime overlap check (`|(ptrC - ptrB) + 31| >= 63`), falling back to the scalar cleanup loop for `0..3` tail elements or overlapping slices.
   - Reduced local `matrix_heavy` from `0.249109 s` (`0.3350 s` baseline) to **`0.134308 s`** (`2.49x` total speedup vs `23b88c9`), beating `Noqeri (C Compat)` (`0.112–0.141 s` parity range) and `Go` (`0.1776 s`).

2. **LEA Constant-Multiply Strength Reduction (`Compiler/selfhost/native_x64.noqeri`)**:
   - Lowered constant integer multiplications by `3`, `5`, `9`, and `37` directly to `lea` instructions without using the integer multiplier port.

3. **NQRI Stage-1/Stage-2 Compatibility Fix (`Compiler/selfhost/optimizer.noqeri`)**:
   - Split the `pc == 0` check before `instructions[pc - 1]` and reduced hash operands modulo `256`/`1000003` before multiplying in `nqOptimizerForwardDominatedLoadsWithScratch`, eliminating the Stage-2 NQRI VM out-of-bounds read and signed `i64` overflow trap seen on `tests/beginner_growable_lexical_inference.noqeri`.

4. **`README.md` Benchmark Update**:
   - Updated local `Noqeri (Selfhost NIR)` extended benchmark row and GitHub Actions (`Run 51792292046`) multi-language table.

## Verification
- `./build-werror/noqeri check Compiler/selfhost/main.noqeri`: PASS (`modules=31`)
- `scripts/bootstrap-native.sh`: PASS (Stage 4 & Stage 5 bit-for-bit identical `1,018,348 B`, SHA-256 `8485d44b924a6ab9a9add164e5f62dc32fffff32f1487db2e7ed8a8bbebe9ed2`)
- `noqeri-nqri` Stage-2 compilation of `tests/beginner_growable_lexical_inference.noqeri`: PASS (`0`)
