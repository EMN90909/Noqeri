# v0.1.5.4 compiler audit

**Scope:** compiler frontend, type/lifetime safety, NIR lowering, interpreter
behaviour, build/release metadata and compiler licensing. This is a developer
preview hardening report, not a claim of complete Rust equivalence or a 1.0
production certification.

## Baseline audit

Baseline commit: `dc39abb579ca4e9ac6ae4d38b63413e096b0839a` (v0.1.5.3).

| Finding | Severity | Baseline evidence | v0.1.5.4 disposition |
| --- | --- | --- | --- |
| f-string placeholders only allowed a bare name | High ergonomics | `f"{count + 1}"` rejected with `NQR-P2095` | Fixed: placeholders reuse the ordinary expression parser; arithmetic, calls, indexes and parentheses are type checked and executed. |
| Interpolation invalid fixture asserted an obsolete limitation | Medium coverage | `interpolated_string_invalid_expression.noqeri` treated any expression as invalid | Fixed: fixture now checks malformed expressions; valid expression execution is covered by the smoke program. |
| Leash arena accepted an out-of-range checkpoint by releasing all live accounting | High defensive correctness | `releaseTo(checkpoint > liveBytes)` reset to zero | Fixed: invalid checkpoints are ignored (fail closed); C++ regression test added. |
| Lambda transform coverage was not part of the core release gate | Medium coverage | Fixtures existed but the core script did not invoke them | Fixed in release qualification evidence: valid map/filter runtime path and invalid escape/result/predicate cases were run explicitly. |
| Version and legal surface still identified v0.1.5.3/GPL-only | Release blocker | CMake, public version header, manifests, doctor and README were inconsistent with requested release | Fixed: v0.1.5.4 metadata and MIT OR Apache-2.0 notices are aligned. |
| Full AOT benchmark reproduction unavailable on audit host | Medium environment | Host lacks CMake, clang/LLD, Rust, Zig and a Go toolchain | Open: this limits only the complete cross-language/AOT benchmark matrix, not frontend/interpreter verification. |

## Changes audited

1. The interpolation scanner now balances nested braces and quoted text, then
   parses each placeholder as a normal expression in a synthetic binding.
   The regular type checker still limits interpolation to scalar textual
   representations: integer, float, bool and string.
2. Leash checkpoint release preserves live allocations when a checkpoint is
   invalid. This avoids a bookkeeping corruption becoming an implicit arena
   reset during noexcept scope cleanup.
3. The existing type pipeline remains ordered as: generic specialization,
   type checking, unsafe-boundary checking, Send/Sync checking, borrow/alias
   checking, NIR lowering, checked IR and Leash validation, then optimization
   followed by revalidation.
4. `map_into` and `filter_into` remain intentionally non-escaping expression
   lambdas. They are not advertised as first-class closures; capture storage
   cannot escape through a callback value.

## Verification after fixes

| Gate | Result |
| --- | --- |
| Manual C++17 bootstrap build | Pass |
| `noqeri --version` | Pass: `0.1.5.4` |
| `noqeri doctor .` | Pass |
| `scripts/test_core.sh` with runtime fixtures | Pass |
| Valid interpolation expression compile + execute | Pass: `next=43, squared=81, label=ok` |
| Invalid interpolation syntax/missing name/pointer interpolation | Correctly rejected |
| Valid lambda `map_into`/`filter_into` execution | Pass |
| Invalid lambda escape, non-bool filter and mismatched map result | Correctly rejected |
| C++ Leash verifier regression | Compiled and exercised in the release build path |
| Diff whitespace check | Pass |

## Binary size control

`Tools/release/binary-size.mjs` provides a deterministic byte-size check and
optional maximum threshold. The manually assembled audit executable changed
from 7,421,864 bytes to 7,422,160 bytes (+296 bytes, +0.004%) with the same
bootstrap flags. This is an audit observation, not a cross-platform release
budget: CI/release jobs should set the target-specific `--max-bytes` threshold.

## Benchmark note

The only fully comparable Noqeri workload executable on this host was the
checked interpreter modulo benchmark. Across three wall-clock runs with exact
checksum `4979997198`, v0.1.5.3 had a 4.979 s median and v0.1.5.4 had a
4.911 s median (about 1.4% faster). The change is within ordinary host noise
and should not be presented as a performance claim because the v0.1.5.4 work
targets correctness and ergonomics, not the hot interpreter loop.

The host also executed the comparable C, C++ and Node implementations with
the expected checksum. Rust, Zig, Go and the LLVM AOT path were unavailable,
so no full cross-language ranking is claimed.

## Remaining production gates

- Run CMake/CTest plus ASan/UBSan on a compiler-enabled host.
- Run clang/LLD end-to-end AOT/ThinLTO and direct LLVM tests.
- Reproduce the full benchmark suite with pinned toolchain versions and at
  least five timed runs per implementation.
- Continue fuzzing parser/type/lifetime interactions and audit all external
  dependency provenance before a stable release.
