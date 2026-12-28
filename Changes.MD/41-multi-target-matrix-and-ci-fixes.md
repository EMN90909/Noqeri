# 41 — Multi-Target Matrix (24 Targets) & CI Failure Fixes

## Summary
1. **24-Target Matrix in NIR, SHLite, SH LLVM & Pure-Noqeri Runtime**:
   - Added 24-target matrix support in `Compiler/selfhost/targets.noqeri` covering **Linux, Windows, OpenBSD, macOS, FreeBSD, Android** across **64-bit, 32-bit, 16-bit, and 8-bit** (`nqMatrixTarget*`).
   - Wired target selection (`targets` subcommand and `--target=<os>-<bits>` / `--target <os>-<bits>`) across `Compiler/selfhost/cli_pure.noqeri`, `Compiler/selfhost/shlite_cli.noqeri`, `Compiler/selfhost/native_pipeline.noqeri`, `Compiler/selfhost/llvm_emitter.noqeri` (`nqLlvmEmitModuleForTarget`), and `Compiler/selfhost/c_emitter.noqeri` (`nqCEmitModuleForTarget`).
   - Added pure-Noqeri multi-OS/bitwidth runtime support in `Runtime/noqeri/target_rt.noqeri` and verification in `tests/multi_target_matrix_test.sh` (all 24 targets tested across NIR, SHLite, SH LLVM, and pure-Noqeri runtime).

2. **Direct LLVM & Scalar Arithmetic / Division Matrix Fixes (`52280159781`, `52280159562`)**:
   - Updated `Include/noqeri/direct_llvm.hpp` with `normalizeScalar(TypeKind, val)` for narrow integer widths (`i8/u8/i16/u16/i32/u32`) and `varKinds`/`regKinds` unsignedness propagation across parameters, `Store`, `Load`, and `Binary`.
   - Updated `tests/native_division_matrix.py` so `u64` prints unsigned matching `DirectLlvm`'s `@nq_print_u64` (`376/376` matched at `-O0` and `-O3`).
   - Verified `native_narrow_arithmetic.noqeri` (`NARROW_O0=PASS`, `NARROW_O3=PASS`).

3. **Selfhost C11 Emitter & Stage-2 Parity / Graphics / Growable Lists / Portable Web ABI (`52280159561`, `52280159602`, `52280159713`, `52280159529`)**:
   - Updated `Compiler/selfhost/c_emitter.noqeri`:
     - Emitted `nq_make_slice`, `MakeSlice`, `SliceData`, `SliceLen`, `Addr`, `len()`, `regArrayLen`/`symArrayLen` tracking across `StackAlloc`/`Store`/`Load`.
     - Emitted `nq_list_t` and `nq_list_{new,append,length,at,set,pop,clear,close}` C11 runtime helpers and mapped `nqLowerListSymbol` IDs so `tests/beginner_growable_lexical_inference.noqeri` compiles, links, and returns `0`.
     - Emitted file-scope C11 function prototypes without redundant `extern` to satisfy `tests/portable_abi_registry.py`.
     - Added `LoadMemory`/`StoreMemory`/`PtrAdd` width scaling (`1/2/4/8`) and `(uint64_t)` casts on unsigned comparisons.
   - Updated `Compiler/toolchain.cpp` (`-Dmain=noqeri_generated_main` when `!options.directLlvm`; scanned `program.entry` + `program.functions` and matched `websocket` in `PortableCBackend::requiredLibraries`), `Compiler/bootstrap/cli_host.cpp` (resolved `libnoqeri-abi.so` with `-Wl,-rpath` and skipped `-static` when linking a shared runtime), and `Compiler/bootstrap/abi_runtime_host.cpp` (implemented POSIX `httpServerListen`, `httpServerAccept`, `httpServerRespondTyped`, `httpServerClose`, `websocketUpgrade`, `websocketSendText`, `websocketReceiveText`, `websocketClose`).
   - Updated `tests/portable_mail_abi.noqeri` and `examples/graphics_demo.noqeri` with `// @tib(own=borrowed)` for borrowed C pointer externs.
   - Removed stale legacy `portable_c_backend.cpp`-only assertions (`ai_native_gemm`, `owned_collections_native`, `NQR-C8212`) from `tests/portable_abi_registry.py`.
   - Updated `.github/workflows/portable-native-c.yml` to build `--target noqeri noqeri_abi`.

4. **REV, MCP Stdio & Selfhost `--rev` (`52280159557`)**:
   - Fixed `--rev` constant in `Compiler/selfhost/cli_pure.noqeri` (`508508122413`).
   - Updated `CMakeLists.txt` (`NOQERI_COMPILER=$<TARGET_FILE:noqeri-cpp-oracle>` for `noqeri-mcp-stdio`), `tests/mcp_stdio_smoke.py` (`noqeri-cpp-oracle` fallback), and `.github/workflows/rev.yml` (`bootstrap-native.sh` in `cross-repo-e2e`).

## Remaining Known Gap
- `tests/owned_collections_native.noqeri` (`stage2-inference-owned.yml`, `52280159551`): uses `Outcome<bool>` generic syntax and non-scalar `error_init` parameters, which `DirectLlvm` rejects (`NQR-K5204`) and `selfhost` does not yet parse (`-102`).
