# Maintenance Cycle 07: REV (Replayable Effect Virtualization)

## Overview
Implemented **REV (Replayable Effect Virtualization)** across Noqeri 0.1.6 and the surrounding Noethric ecosystem (`Noqeri`, `Spool`, `NoeQLx`, `Waslor`/`Gantry`, `Stashes`, `Tern`, and `Lath`).

## Components Implemented & Verified

1. **Noqeri Core (`Noqeri`)**
   - **Core Engine**: [rev.hpp](file:///home/antigravity/EMN90909/Noqeri/Include/noqeri/rev.hpp) & [rev_runtime.cpp](file:///home/antigravity/EMN90909/Noqeri/Runtime/native/rev_runtime.cpp)
     - Explicit runtime modes (`live`, `record`, `replay`, `simulate`, `verify`) with strict no-silent-fallback enforcement during replay.
     - Canonical binary `.nqrev` journal (`NQREV\x01\x00\x00`), chained SHA-256 event/root hashes, `.nqrev.json` export, `.nqrev.lock`, `.nqeffect`, `.nqreplay`, and `.nqproof`.
     - Privacy-aware redaction for sensitive keys, causal parent tracking, `forkAt(seq)`, and `diff(a, b)` divergence diagnostics.
   - **Language & Compiler**: [ast.hpp](file:///home/antigravity/EMN90909/Noqeri/Include/noqeri/ast.hpp), [parser_host.cpp](file:///home/antigravity/EMN90909/Noqeri/Compiler/bootstrap/parser_host.cpp), [type_checker.cpp](file:///home/antigravity/EMN90909/Noqeri/Compiler/type_checker.cpp)
     - `effect Name { op(...) -> T }` declarations and `uses Effect1, Effect2` function clauses.
     - Standard library module [Lib/std/rev.noqeri](file:///home/antigravity/EMN90909/Noqeri/Lib/std/rev.noqeri).
   - **Effect Boundary & CLI**: [abi_runtime_host.cpp](file:///home/antigravity/EMN90909/Noqeri/Compiler/bootstrap/abi_runtime_host.cpp), [cli_host.cpp](file:///home/antigravity/EMN90909/Noqeri/Compiler/bootstrap/cli_host.cpp)
     - `noqeri rev <record|replay|inspect|verify|diff|fork|effect-schema|gantry-run>`.
   - **Tests**: `tests/cpp/rev_runtime_test.cpp` (`noqeri-rev-runtime` CTest) and `tests/rev_record_replay.noqeri`.

2. **Ecosystem Integrations**
   - **Spool**: [rev_journal.noqeri](file:///home/antigravity/EMN90909/Spool/src/spool/rev_journal.noqeri) & `tests/spool_rev_test.noqeri` (checkpoint commit, crash recovery frontier, replay, divergence).
   - **NoeQLx**: [rev_journal.sql](file:///home/antigravity/EMN90909/NoeQLx/schema/rev_journal.sql), [rev_store.noqeri](file:///home/antigravity/EMN90909/NoeQLx/src/rev_store.noqeri) & `tests/noqlx_rev_test.noqeri` (trace storage, causal queries, snapshots, retention, redaction).
   - **Waslor / Gantry**: [rev.go](file:///home/antigravity/EMN90909/Waslor/internal/gantry/rev.go) & `rev_test.go` (MCP tool schema hashing, quota, redaction, replay, divergence).
   - **Stashes**: [rev_artifacts.go](file:///home/antigravity/EMN90909/Stashes/internal/rev/rev_artifacts.go) & `rev_artifacts_test.go` (signed `.nqrev` artifacts & compatibility locks).
   - **Tern**: [rev_middleware.noqeri](file:///home/antigravity/EMN90909/Tern/src/rev_middleware.noqeri) & `tests/tern_rev_test.noqeri` (web request traces & browser-safe replay metadata).
   - **Lath**: [rev-trace.ts](file:///home/antigravity/EMN90909/Lath/lib/rev-trace.ts), [RevTraceExplorer.tsx](file:///home/antigravity/EMN90909/Lath/components/RevTraceExplorer.tsx) & `tests/rev-trace.test.mjs` (visual timeline, fork, redaction, divergence UI).
