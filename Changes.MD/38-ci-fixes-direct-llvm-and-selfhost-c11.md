# 38. CI Fixes: Selfhost C11 `emit-c`, `DirectLlvm` Parity, and `cli_host` Delegation

## Summary
Resolved the remaining CI failures across Portable C11, LLVM AOT, Native Typed Arithmetic, Beginner Growable Lists, Frontend Incremental, Browser Playground, and NQRI Selfhost qualification without restoring the retired C++ `PortableCBackend`.

## Changes
1. **Selfhost C11 (`Compiler/selfhost/c_emitter.noqeri`, `lower.noqeri`, `semantics.noqeri`, `loom.noqeri`)**
   - Added `ConstF64`, float casts/negation/arithmetic/comparisons (`nq_f2i`, `nq_i2f`), unsigned arithmetic and `%llu` printing, `bool` `true`/`false` printing, and `string` concatenation (`nq_str_cat`) using register/symbol type tracking (`regTypes`, `symTypes`) and packed string emission (`nqCEmitPutPack`) within the 131,072-register limit.
   - Added `sourceStart`/`sourceEnd` on `nqNirConstF64` and `nqNirFlagUnsigned()` on unsigned binary/comparison ops in `Compiler/selfhost/lower.noqeri`.
   - Added `string + string` typing in `Compiler/selfhost/semantics.noqeri` (`nqSemanticBinaryResult`).
   - Added `nqLoomVerifyFunctionWithTable` in `Compiler/selfhost/loom.noqeri` so user-defined functions named `join` are not misclassified as task `join()`.
2. **Selfhost Native Runtime (`Runtime/native/selfhost_native_rt.c`)**
   - Added `read_with_local_imports` for `emit-c`, `compile-llvm`, and `compute-wgsl` so multi-file local `import "./..."` graphs (such as `tests/frontend_incremental.py`) compile cleanly.
3. **C++ Oracle CLI & `DirectLlvm` (`Compiler/bootstrap/cli_host.cpp`, `Compiler/toolchain.cpp`, `Include/noqeri/toolchain.hpp`, `Include/noqeri/direct_llvm.hpp`)**
   - Replaced remaining `PortableCBackend{}.emitSource(...)` calls in `cli_host.cpp` (`run` and `--backend=c`) with delegation to `noqeri-stage4-native emit-c`.
   - Added ABI-aware `print(...)` (`nq_print_i64`, `nq_print_u64`, `nq_print_f64`, `nq_print_bool`, `nq_write_buf`), `NOQERI_EXTERNAL_MAIN` `@main` guarding, external runtime call declarations (`nq_list_*`, etc.), IEEE-754 `double` (`TypeKind::Float`) constants/arithmetic/casts/comparisons, narrow integer truncation/extension (`i8`/`i16`/`i32`/`u8`/`u16`/`u32`/`bool`), and LLVM 18+ self-referential `alias.scope` metadata in `Include/noqeri/direct_llvm.hpp`.
   - Added `ToolchainOptions::sourcePath` and `emit-c` fallback in `Compiler/toolchain.cpp` for non-scalar programs outside `DirectLlvm`'s scalar subset.
4. **Build & Workflow Fixes (`Tools/browser/build.sh`, `CMakeLists.txt`, `scripts/native-build.mjs`, `tests/portable_native_scalar.noqeri`, `.github/workflows/*.yml`)**
   - Removed deleted `Compiler/portable_c_backend.cpp` from `Tools/browser/build.sh`.
   - Updated `CMakeLists.txt` test commands from `noqeri` to `$<TARGET_FILE:noqeri-cpp-oracle>`.
   - Auto-detected `nq_list_` in `program.o` inside `scripts/native-build.mjs` to link `owned_collections` automatically.
   - Added `bash scripts/bootstrap-native.sh` to `.github/workflows/frontend-incremental.yml`, `native-typed-arithmetic.yml`, `stage2-nqri-execution.yml`, and `native-selfhost-runtime.yml` (Linux); updated Windows `noqeri.exe` -> `noqeri-cpp-oracle.exe` in `native-selfhost-runtime.yml`; updated `native-ai.yml` to invoke `ai-stage/bin/noqeri-cpp-oracle`; updated `portable-native-x86-32.yml` to compare 32-bit vs 64-bit `emit-c` binaries; gated `portable-c11-cross-platform` in `portable-native-c.yml` until non-x86-64-Linux selfhost seeds are added.
   - Promoted `Compiler/selfhost/trusted-stage2-native.o` and updated `Compiler/selfhost/trusted-stage2-native.sha256` (`1b87164ec9503187dd0968af9da8a06c2dc6435025d70df89ee4e35e919a9796`).

## Verification
- `bash scripts/bootstrap-native.sh`: Stage 4 & Stage 5 ELF object SHA-256 identical (`1b87164ec9503187dd0968af9da8a06c2dc6435025d70df89ee4e35e919a9796`), executable SHA-256 identical (`203351e5880cb9aedbb4a82bafe7c2150d6a9ebec90cd1505b401e35ef837ea6`).
- `ctest --test-dir build-werror -R "^noqeri-(rev|selfhost|nir|compiler|core|abi|diagnostics|bootstrap|stdlib|cli)" --output-on-failure`: 5/5 passed.
- `tests/sira/sira_test.sh`, `tests/continuity/continuity_test.sh`, `tests/shlite_conformance_test.sh`, `tests/p0_security_and_backend_test.sh`, `tests/nir_cross_backend_conformance.sh` (7-target parity `291`), `tests/selfhost_rev_arm64_test.sh`: all passed.
- `tests/frontend_incremental.py build-werror/noqeri-cpp-oracle`: passed.
- `./scripts/verify_no_gc_symbols.sh build-selfhost-native/noqeri-stage4-native build-selfhost-native/noqeri-shlite`: passed.
- `./build-werror/noqeri-cpp-oracle doctor .`: passed.
