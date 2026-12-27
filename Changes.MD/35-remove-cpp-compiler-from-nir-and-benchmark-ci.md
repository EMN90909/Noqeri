# 35. Retire C++ Compiler from Benchmark & Conformance CI; Canonical `noqeri` Selfhost NIR Link

## Summary

1. **Canonical `noqeri` Binary (`scripts/bootstrap-native.sh`)**:
   - Creates `build-selfhost-native/noqeri -> noqeri-stage4-native` after Stage-4/Stage-5 bit-for-bit verification.

2. **Benchmark & Conformance CI Without C++ Compiler**:
   - Removed the `Build hosted compiler` CMake/C++ build step from `.github/workflows/multilang-benchmark.yml` and updated it to run `rebuild_and_benchmark.py --skip-missing` purely with `noqeri-stage4-native` (`Noqeri (Selfhost NIR)`, `Noqeri (SH LLVM)`) and `noqeri-shlite` (`Noqeri (SH Lite)`).
   - Removed the `Build C++ reference oracle` CMake/C++ build step from `.github/workflows/nir-backend-conformance.yml` and added `tests/continuity/continuity_test.sh` as a required CI gate.
   - Updated `benchmarks/suite/rebuild_and_benchmark.py` to query `--version` from `NOQERI_SELFHOST_BIN` when present so the C++ compiler binary is not required.

3. **Remaining C++ Files Not Deleted Yet**:
   - `Compiler/*.cpp` (`21` files) and `Compiler/bootstrap/*.cpp` (`14` files) remain in the tree solely because legacy CMake targets (`noqeri_abi`, `noqeri-rev-*-test`, `graphics-portability.yml`, `portable-native-c.yml`, `rev.yml`, `native-web.yml`, `native-ai.yml`, `stage2-rebuild-candidate.yml`) and `scripts/verify_repository.sh` still reference them.
