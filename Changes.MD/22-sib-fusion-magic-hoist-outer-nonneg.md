# 22. Selfhost NIR SIB Memory Fusion, Loop-Invariant Magic Hoisting, and Outer-Var Non-Negative Modulo

## Summary
- **Dominated Single-Predecessor Edge Load Forwarding (`Compiler/selfhost/optimizer.noqeri`)**:
  - Updated `nqOptimizerForwardDominatedLoadsWithScratch` to track `maxEpoch` and forward `epoch` across single-predecessor forward `Branch`/`Jump` edges (`predCount[t] == 1`).
- **Direct x86-64 SIB Memory Fusion & Callee Register Ordering (`Compiler/selfhost/native_x64.noqeri`)**:
  - Added `nqX64EmitLoadSib64` and `nqX64EmitStoreSib64` and fused `PtrAdd(base, idx, scale, imm=0)` + `LoadMemory`/`StoreMemory` directly into single `[base + idx*scale]` SIB instructions.
  - Reordered `calleeCandidates` to `[3, 14, 15, 12, 13]` (`rbx, r14, r15, r12, r13`) so hot array pointers avoid `r12`/`r13` ModRM `mod=4/5` restrictions.
- **Counted-Loop Magic Constant Hoisting & Non-Negative Power-of-2 Fast Path (`Compiler/selfhost/native_x64.noqeri`)**:
  - Added `unrollMagicActive` to hoist `movabs $magic, %r11` once in counted-loop preheaders (temporarily reserving `poolHw[3]`) and emit 3-byte `imul %r11` inside the unrolled loop.
  - Added single-instruction `shr rax, shPow` / `and rax, mask` for non-negative power-of-2 `Div`/`Mod`.
  - Added `unrollOuterNonNeg` (`cmp oviReg, 1048576; ja`) guarded by `hasDivMod` and pointer/slice exclusion, plus `regBoundClass` class `4` (`Add(4, 4)`), turning all three `% 256` operations in `image_heavy` into single `and $0xff, %rax` instructions.
- **Stage-2 Seed Update**:
  - Promoted Stage-4 bit-for-bit object (`752e7acd88f4f24aff1941791478e3b413a97a710c58152a4a2029f4ab339b3e`) to `Compiler/selfhost/trusted-stage2-native.o` and `Compiler/selfhost/trusted-stage2-native.sha256`.

## Verification
- `./build-werror/noqeri check Compiler/selfhost/main.noqeri`: PASS (`modules=31`).
- `bash scripts/bootstrap-native.sh`: PASS (Stage 4 & Stage 5 100% bit-for-bit identical; validation exit code `42`).
- `ctest --test-dir build-werror -R "^noqeri-(rev|selfhost|nir|compiler|core|abi|diagnostics|bootstrap|stdlib|cli)" --output-on-failure`: 5/5 PASSED.
- `./tests/selfhost_rev_arm64_test.sh` & `./scripts/verify_no_gc_symbols.sh`: PASS.
- Local benchmarks (`rebuild_and_benchmark.py --suite all`):
  - `bandwidth`: `0.077446 s` (`3.47 GB/s`, faster than `C++ g++ -O3` `0.084669 s`, `Go` `0.086686 s`).
  - `modulo_heavy`: `0.144852 s` (down from `0.186778 s`).
  - `matrix_heavy`: `0.092524 s` (AVX2 intact).
  - `image_heavy`: `0.010049 s` (down from `0.014732 s`).
  - `boot`: `0.001700 s`.
