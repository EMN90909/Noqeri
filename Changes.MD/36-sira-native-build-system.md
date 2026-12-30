# 36. Sira (ሥራ) — Native Build System, Incremental Cache & Packager

## Summary
- Implemented **Sira (`Tools/sira/`)** in pure Noqeri, compiled into the unified self-hosted NIR compiler (`noqeri-stage4-native`, symlinked as `build-selfhost-native/sira` and `build-selfhost-native/noqeri`):
  - `Tools/sira/targets.noqeri`: Canonical target registry (`linux`/`x64`, `arm64`, `freestanding` qualified; `windows`, `macos`, `wasm` experimental; `riscv64` unsupported).
  - `Tools/sira/manifest.noqeri`: `project.nqon` schema parser and validator.
  - `Tools/sira/cache.noqeri`: Content-addressed FNV-1a 64-bit cache key computation and hex formatting.
  - `Tools/sira/package.noqeri`: Native `DEBIAN/control` metadata generator.
  - `Tools/sira/sira_core.noqeri`: Unified dispatcher (`baseMode == 15` in `Compiler/selfhost/native_pipeline.noqeri`) and `nqSiraSelfTest`.
- Added `Runtime/native/sira_cli.h` minimal OS/process shim in `Runtime/native/selfhost_native_rt.c` supporting `sira` and `noqeri` unified commands: `new`, `init`, `build`, `run`, `check`, `test`, `fmt`, `clean`, `targets`, `doctor`, `package` (`tar.gz` & `deb`), `add`/`remove`/`tree`/`update`/`fetch`, `install`/`uninstall`, `--selftest`.
- Added documentation (`Doc/SIRA.md`, `Doc/SIRA_TARGETS.md`, `Doc/specifications/SIRA_PACKAGING.md`, `Doc/specifications/SIRA_MANIFEST.md`) and end-to-end test suite (`tests/sira/sira_test.sh`).
- Audited `Compiler/portable_c_backend.cpp`: confirmed `noqeri-stage4-native emit-c tests/portable_native_scalar.noqeri` returns `-963`, so `Compiler/portable_c_backend.cpp` remains retained for `.github/workflows/portable-native-c.yml`.
