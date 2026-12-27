# 37. Retire `portable_c_backend.cpp`, Pure-Noqeri Sira CLI & Minimal Host ABI

## Summary
- **Deleted `Compiler/portable_c_backend.cpp`** and removed it from `CMakeLists.txt`.
  - Updated `Compiler/selfhost/c_emitter.noqeri` to support `nqNirConstF64`, `nqNirConstString`, `nqNirCast` width/sign narrowing (`u8`/`i8`/`u16`/`i16`/`u32`/`i32`/`bool`), unsigned arithmetic flags, indirect `nqNirLoad`/`nqNirStore`, `nqNirAtomicLoad`/`nqNirAtomicStore`, `nqNirFence`, and `nqNirPhi`.
  - Migrated `Compiler/bootstrap/cli_host.cpp`, `tests/nir_cross_backend_conformance.sh`, `.github/workflows/portable-native-c.yml`, and `.github/workflows/portable-native-x86-32.yml` to use the canonical self-hosted `c_emitter.noqeri`.
  - Verified 7-target differential parity (`291` across `x64`, `ll`, `shlite`, `arm64`, `cpp`, `c11`, `vm`).
- **Moved Sira CLI into Pure Noqeri (`Tools/sira/cli.noqeri`, `Tools/sira/sira_entry.noqeri`, `Tools/sira/sira-sources.txt`)**:
  - Deleted `Runtime/native/sira_cli.h`.
  - Compiled `build-selfhost-native/sira` as a standalone pure-Noqeri ELF64 binary (`sira.o` = 110,094 bytes) built by `noqeri-stage4-native` during `scripts/bootstrap-native.sh`.
  - Minimized `Runtime/native/selfhost_native_rt.c` to the host OS/process/fs ABI (`nqHost*`) and scaled `out_cap` dynamically to reduce peak RAM on small/medium builds.
- **Legacy C++ Target Rename**:
  - Renamed the CMake C++ executable target from `noqeri` to `noqeri-cpp-oracle` (retaining an `add_custom_target(noqeri DEPENDS noqeri-cpp-oracle)` compatibility alias for legacy CI workflows).
- **Promoted Seed**: `Compiler/selfhost/trusted-stage2-native.o` + `.sha256` (`8dd09ed1b996b15383d1be2a3e6d1af3e4e356427ce69726b2d482fdc32d45b9`).
