# Production Readiness & Qualification (Noqeri v0.1.6)

> **Current version: Noqeri v0.1.6 (main).** Current source includes compiler-native REV effect capabilities, direct WebAssembly emission, owned scalar-list operations, Leash borrow checking, `noqeri-mcp` stdio daemon, and reproducible NQRI bytecode bootstrap evidence. Native machine-code self-hosting and release-wide cross-OS binary qualification remain separate gates. See [current implementation status](SYNTAX_IMPLEMENTATION_STATUS.md) and [changelog](../CHANGELOG.md).

Noqeri is hardened toward production use with evidence-based gates rather than version-number claims.

## Local Qualification & Verification Commands

Every release-oriented change can be verified locally without consuming hosted CI minutes:

```sh
# 1. Build C++17 hosted compiler, runtime libraries, and verify Stage-1 -> Stage-2 -> Stage-3 NQRI byte equality
./scripts/build.sh

# 2. Verify repository structure, Noqeri-owned source floors, and zero legacy extension leaks
sh scripts/verify_repository.sh

# 3. Run production doctor and security/lockfile audit
./build/noqeri doctor .
./build/noqeri audit .

# 4. Run core conformance and runtime suites
NQ=./build/noqeri NOQERI_RUNTIME_TESTS=1 sh scripts/test_core.sh
node tests/version-track.test.mjs
node tests/release-qualification.test.mjs

# 5. Run full release qualification harness (writes build/release-qualification/report.json)
node scripts/qualify-release.mjs
```

For memory-safety, race, and integer-overflow diagnostics on `.noqeri` programs:

```sh
node Runtime/noqeri-quality.mjs run --check-memory examples/hello.noqeri
node Runtime/noqeri-quality.mjs test --race tests
node Runtime/noqeri-quality.mjs test --overflow tests
```

## Implemented Source Surfaces

- Noqeri-owned Stage-1/Stage-2 bootstrap source under `Compiler/selfhost/` with SHA-256 pin verification (`Compiler/selfhost/stage1-seed.sha256`).
- Noqeri-owned AST, parser-policy, semantic, NIR, optimizer, target/ABI, backend/link, formatter, and LSP modules.
- Package manager (`noqeri pkg`) with SemVer selection, SHA-256 cache verification, offline mode, dependency-depth/conflict limits, path-traversal rejection, and `noqeri.lock` integrity records.
- Database engines (`noqeri sql` / NoeSQL and legacy `noqeri db` / NoqeriDB) with parameterized query policies and WAL/recovery modules.
- Complete standard library (`Lib/std/`, 170+ `.noqeri` modules) and target descriptions for Linux, macOS, and Windows on x86-64 and ARM64.

## Gates That Decide a Full Production Release

A source file existing is not equivalent to a proven compiler/database/runtime implementation. Before a full cross-platform release claim, local release evidence must include:

- Stage-1 -> Stage-2 -> Stage-3 compiler rebuild and semantic-equivalence comparison (`build/nqri-selfhost-proof.txt`);
- positive/negative language conformance and fuzzing (`Tools/fuzz/generator.noqeri`);
- independent validation of emitted PE/COFF, ELF, and Mach-O objects;
- executable/link tests on Windows x64/ARM64, Linux x64/ARM64, and macOS x64/ARM64;
- cross-compilation fixtures, static/shared libraries (`noqeri build-lib`), and debug-symbol validation;
- database crash/fault injection, WAL recovery, corruption, transaction atomicity/isolation, and index/constraint tests;
- package-manager tamper/offline/dependency-conflict tests;
- performance and memory regression suites (`benchmarks/suite/median_gate.py`);
- reproducible signed release artifacts.
