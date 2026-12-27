# Sira (ሥራ) — Noqeri Native Build System & Packager

Sira is Noqeri's official native build system, project manager, incremental compiler driver, Stashes dependency orchestrator, and application packager.

## Design

- **Unified Toolchain Binary**: `sira` and `noqeri` share the exact same self-hosted NIR compiler binary (`noqeri-stage4-native`), target registry, incremental cache, and diagnostics.
- **Noqeri-Native Core (`Tools/sira/`)**:
  - `targets.noqeri`: Canonical target resolution & qualification status (`nqSiraResolveTarget`, `nqSiraTargetStatus`).
  - `manifest.noqeri`: `project.nqon` parser & schema validator (`nqSiraParseManifest`).
  - `cache.noqeri`: Content-addressed FNV-1a cache key hashing (`nqSiraComputeCacheKey`, `nqSiraFormatHex64`).
  - `package.noqeri`: Debian `DEBIAN/control` metadata emitter (`nqSiraEmitDebControl`).
  - `sira_core.noqeri`: Self-test suite & dispatcher (`nqSiraSelfTest`, `nqSiraDispatch`).
- **Minimal C OS/Process Shim**: `Runtime/native/sira_cli.h` handles filesystem traversal, `fork`/`execvp` linker invocation, and archive/package tool execution.

## Commands

```bash
sira new <name> [--app|--lib]
sira init [--app|--lib]
sira build [--target=<t>] [--profile=shlite] [--release] [--lib] [--json]
sira run [--target=<t>] [--profile=shlite] [--release]
sira check
sira test
sira fmt [--check]
sira clean
sira targets
sira doctor
sira package [--format tar.gz|deb] [--target=<t>]
sira add <pkg> [ver]
sira remove <pkg>
sira tree
sira update | fetch
sira install [--prefix <dir>]
sira uninstall [--prefix <dir>]
```

All commands are also available under `noqeri <cmd>` or `noqeri sira <cmd>`.
