# Maintenance Cycle Report: Shift UB Hardening in Optimizer

- **Date**: December 19, 2026
- **Component**: Noqeri Compiler Optimizer (`Compiler/optimizer.cpp`)
- **Author**: Autonomous Compiler Maintenance Engineer (EMN90909)

## Overview & Motivation
During compiler constant folding of bitwise shift operations (`<<` and `>>`), shifting integer operands by values greater than or equal to their bit-width (or negative values) previously relied on masking with `63ULL`. For narrower integer types (`u8`, `i8`, `u16`, `i16`, `u32`, `i32`), this could cause undefined behavior or semantic discrepancies when compared to standard language semantics (inspired by Rust, Zig, Go, and LLVM `instcombine` rules).

## Changes Implemented
1. Added `typeBitWidth(TypeKind)` helper to determine exact bit widths (8, 16, 32, 64) for all integer types.
2. Updated shift folding (`<<` and `>>`) in `fold()` to perform explicit bounds checks against the type's bit width:
   - Left shift (`<<`) with out-of-bounds shift amounts yields `0`.
   - Logical right shift (`>>` on unsigned types) with out-of-bounds shift amounts yields `0`.
   - Arithmetic right shift (`>>` on signed types) with out-of-bounds shift amounts correctly preserves sign bit propagation (`~0` for negative numbers, `0` for non-negative numbers).
3. Completely eliminated host compiler undefined behavior during compile-time evaluation.

## Verification & Testing
- Ran full core test suite (`./scripts/test_core.sh`), verifying stage-2 compilation, selftests, and ecosystem tooling tests. All tests passed successfully.
