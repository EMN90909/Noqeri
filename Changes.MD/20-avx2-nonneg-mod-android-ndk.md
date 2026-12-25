# 20. Selfhost NIR AVX2 AXPY Vectorization, Non-Negative Modulo Optimization, and Android NDK CSPRNG Guard

## Summary
- **AVX2 `8 x i64` AXPY Vectorization with `.data`-Cached `CPUID`/`XGETBV` Dispatch (`Compiler/selfhost/native_x64.noqeri`)**:
  - Added `nqX64EmitAvx2AxpyVec` using 256-bit `YMM` instructions (`vpmuludq`, `vpsrlq`, `vpsllq`, `vpaddq`, `vmovdqu`) unrolled 2x (`8 x i64` elements per iteration) with `vzeroupper` exit and automatic SSE2 fallback.
  - Cached the runtime `CPUID` + `XGETBV` capability probe in an 8-byte `.data` slot (`avxCapOff`) via `R_X86_64_PC32` relocation so `CPUID` executes at most once per process (eliminating VMEXIT overhead inside hot nested loops) and fixed the `bound - 8` loop bound guard.
- **Overflow-Safe Non-Negative Range Tracking & Direct `rcx` Remainder Store (`Compiler/selfhost/native_x64.noqeri`)**:
  - Added `regBoundClass` (`[0, 2^20]`, `[0, 2^31]`, `[0, 2^52]`) with a one-time preheader `iv >= 0` check (`unrollIvNonNeg`) for 31-bit non-negative constant-bound counted loops.
  - When the dividend is provably non-negative, skipped the signed negative-dividend correction (`mov rax, rcx; sar rax, 63; sub rdx, rax`) in constant-divisor magic division/modulo and stored `Mod` results directly from `rcx` (`resHw = 1`).
- **Android NDK `getrandom` Portability Fix (`Runtime/native/rev_runtime.cpp`)**:
  - Guarded `::getrandom(...)` with `#elif defined(__linux__) && (!defined(__ANDROID__) || (defined(__ANDROID_API__) && __ANDROID_API__ >= 28))` so Android NDK ABIs below API 28 cleanly fall back to `/dev/urandom` instead of failing to compile.
- **Stage-2 Seed & README Update**:
  - Promoted Stage-4 bit-for-bit object (`0e49a8115ee85aad8dacccd6dc814e912f41b30b12b1b7ec6cf3c88f462ca977`) to `Compiler/selfhost/trusted-stage2-native.o` and `Compiler/selfhost/trusted-stage2-native.sha256`.
  - Updated `README.md` extended benchmark table with verified local `Noqeri (Selfhost NIR)` results.

## Verification
- `./build-werror/noqeri check Compiler/selfhost/main.noqeri`: PASS (`modules=31 target=x86_64-unknown-none`).
- `cmake --build build-werror --target noqeri_rev`: PASS.
- `bash scripts/bootstrap-native.sh`: PASS (Stage 4 & Stage 5 ELF objects and linked executables 100% bit-for-bit identical; validation exit code `42`).
- `ctest --test-dir build-werror -R "^noqeri-(rev|selfhost|nir|compiler|core|abi|diagnostics|bootstrap|stdlib|cli)" --output-on-failure`: 5/5 passed.
- `./tests/selfhost_rev_arm64_test.sh`: PASS (x86-64 REV ordering, AArch64 QEMU execution, bounds traps).
- `./scripts/verify_no_gc_symbols.sh ./build-werror/noqeri ./build-selfhost-native/noqeri-stage4-native`: PASS.
- Local multi-language benchmark (`rebuild_and_benchmark.py --suite all --workloads modulo_heavy,matrix_heavy,sort_heavy,image_heavy,bandwidth,boot`):
  - `matrix_heavy`: `0.134308 s -> 0.091732 s` (faster than `C Compat` `0.114837 s`, `Go` `0.179140 s`, `JS` `0.801336 s`, `Python` `37.626781 s`).
  - `modulo_heavy`: `0.186778 s -> 0.148793 s` (faster than `Go` `0.279489 s`, `JS` `0.810318 s`, `Python` `33.809424 s`).
  - `bandwidth`: `0.084531 s` (`3.18 GB/s`, faster than `C++ g++ -O3` `0.085328 s` / `3.15 GB/s`, `Go` `0.088999 s`).
  - `image_heavy`: `0.012304 s` (faster than `Go` `0.015821 s`, `JS` `0.089056 s`, `Python` `0.924553 s`).
  - `boot`: `0.001723 s` (faster than `C gcc -O3` `0.002670 s`, `Rust` `0.002378 s`, `Go` `0.005065 s`).
