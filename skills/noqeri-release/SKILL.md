---
name: noqeri-release
description: Verify Noqeri release readiness without overstating bootstrap, backend or runtime guarantees.
license: repository
---

# Noqeri release verification

Read `AGENTS.md`, `Doc/PRODUCTION_READINESS.md`, `Compiler/selfhost/BOOTSTRAP.md`, `SECURITY.md` and current version/changelog files.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --target noqeri --parallel 2
ctest --test-dir build -C Release --output-on-failure
./bootstrap.sh
./build/noqeri doctor .
```

Distinguish built, tested, NQRI bootstrap verified, native self-host verified, backend verified and production ready. They are separate claims.

The active release is v0.1.6. Release qualification includes the Stashes archive compatibility gate, the REV language-core and cross-platform test targets, the MCP stdio contract, and benchmark workload-equivalence verification. A green Linux job alone does not qualify Windows or macOS REV binaries.

Do not ignore failed jobs, treat historical reports as current evidence, call an experimental backend stable, or change a gate to make output green. If a required gate cannot run, report the blocker and leave the claim unverified.

