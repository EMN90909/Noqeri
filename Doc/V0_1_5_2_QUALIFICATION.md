# v0.1.5.2 development candidate

The source version is advanced to 0.1.5.2; this does not publish a release or
assert production readiness. See InternalDocs/RELEASE_PROCESS.md.

## New implementation
- Experimental `--backend=llvm-direct` generates LLVM IR directly for a closed
  64-bit integer/boolean scalar subset (private calls, local storage, arithmetic,
  comparisons, branches and returns). Unsupported NIR fails closed. The existing
  LLVM-via-C11 path remains the default. LLVM can promote private slots to SSA;
  runtime initialization guards preserve checked behavior on this subset.
- Explicit-length array and slice constructions lower an existing bounds check
  against the original storage extent (zero is allowed). Checked execution
  additionally checks allocation extent, overflow and null backing.
- Active language/compiler version and STASH compatibility gate advance to 0.1.5.2
  without changing ABI v2. Earlier supported archive versions remain accepted.

## Evidence in this editing environment
The direct emitter was compiled using Clang C++17 at -O0 and -O3 with
AddressSanitizer and UndefinedBehaviorSanitizer against reproduced NIR/type
declarations. Its generated fixture was compiled and executed at -O0 and at
-O3 with static ThinLTO/LLD; both returned 42. readelf reported no dynamic
section in the static fixture. SSE4.2, AVX2 and AVX-512 flag builds produced
x86-64 objects; these do not establish specialized vector kernel execution.
Unsupported operation, jump and call cases were rejected by the component tests.
The committed emitter and test blob hashes match the tested local files.

The repository cannot be cloned in the current environment (GitHub DNS
unavailable). Compiler integration, slice regression execution, CTest,
self-hosted parity, archive migration tests, real workloads and other platforms
are not yet qualified. No release binaries, signatures or stable tag produced.

## Remaining release blockers
- General direct NIR-to-LLVM including pointers, aggregates, floats, division,
  runtime/ABI calls and module export ABI.
- Full Leash moves, deterministic destruction, interprocedural alias effects,
  typed thread ownership transfer and true data-race prevention.
- Full checked pointer provenance and initialized-byte modeling.
- Etch kernel-specific CPU/GPU specialization including CUDA.
- Loom automatic static native-library/STASH linking and cross-platform SDKs.
- Full local build, regression/sanitizer/fuzz/corpus/security/reproducibility
  gates, signed artifacts and validated performance evidence.

Use the release process rather than treating the version string as certification.
