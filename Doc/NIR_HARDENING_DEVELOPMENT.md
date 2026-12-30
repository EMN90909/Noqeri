# NIR hardening (development, not a release)

This work does not change the compiler or language version, SDK release tags,
trusted Stage-2 seed, or published installers.

## What changed

- **Leash:** one CFG worklist verifier for every function, rather than a linear
  escape-only fallback above 8,192 instructions. Track full value IDs, input-sized
  block/symbol inventories, edge-joined local provenance, and monotone may-stack
  value provenance. Reject an escape proven by any reachable predecessor;
  volatile is no longer mistaken for unsafe authorization. A checked 128 MiB
  per-allocation limit refuses resource exhaustion; it never skips verification.
  The lexical frontend still owns precise move/borrow semantics; this does not
  claim complete interprocedural or memory-cell provenance.
- **Workspaces:** Leash, Loom, native optimizer and Etch use input-sized,
  reclaimable native analysis mappings. Native optimization validates original
  NIR and revalidates rewritten NIR. Fixed optional optimization caches can lose
  an opportunity, not a safety fact. The NQRI seed and some frontend/backend
  arenas still have explicit bounded capacities; these are not removed or
  relabeled as unlimited.
- **Optimizer:** exact load-address/offset/width/type/flag identity within a basic
  block replaces lossy hashed alias signatures and speculative edge epochs.
  Writes, calls, atomics and observable effects invalidate facts. Register
  redefinitions invalidate cached copies/checks. Address-taken overflow abandons
  range optimization, and unused trapping operations remain executable.
  Removed unqualified conditional branch threading and invalid LLVM alias-scope
  metadata. LLVM modules emit exactly one requested target triple.
- **SH Lite:** local imports, declared effect calls, larger fallback workspace,
  shared Leash/Loom/REV/Continuity gates, and sized optimization. Unsupported
  generic and machine constructs still fail closed. Linux x64 is its sole
  native executable target; unsupported target flags are rejected.
- **Targets:** legacy descriptor enumeration is not a platform qualification
  matrix. Reject unqualified 8/16-bit hosted ABIs and macOS 32-bit. Add explicit
  Linux ARM64 and macOS ARM64 LLVM/C target descriptors, and route Linux ARM64
  object requests to the native AArch64 emitter. An emitted object is not
  execution evidence.

## Tests and evidence

`tests/nir_analysis_hardening.noqeri` exercises 9,100 instructions, >1,024
blocks, >256 symbols, register IDs above 12,000, positive and escaping joins,
Loom balanced/leaked exits, and exact alias keys, writes and volatile barriers.
`tests/nir_optimizer_differential.py` compares 24 generated cases against an
independent seeded arithmetic oracle, using NIR, SH Lite, C11 and LLVM when
clang is provided. The existing suite no longer substitutes x64 results for
unexecuted platforms.

The development-only CI workflow bootstraps Stage-4/5, executes native Linux
x64 and ARM64 (QEMU), and executes generated C11 and LLVM on Linux x64, Linux
ARM64, Windows x64, Intel macOS and Apple Silicon. The workflow has read-only
permissions and does not publish anything. A passing job is required before
claiming that specific target executed. FreeBSD, OpenBSD, Android, microcontroller
and further architecture execution remain unqualified by this workflow.

Follow-up work on manifest privilege, conservative interprocedural lifetimes,
direct native scalar target objects and separate execution/benchmark gates is
documented in [NIR follow-up qualification](NIR_FOLLOWUP_QUALIFICATION.md).
