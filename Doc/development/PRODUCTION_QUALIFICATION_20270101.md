# Noqeri development production qualification

This branch is a **candidate**, not a published release. It retains the legacy C++ compiler as a verification/bootstrap reference until an oracle-free installed SDK passes all replacement gates.

## Tested changes

- Lexical binding identity follows declaration offsets rather than spelling hashes; tests cover shadowing, same-hash local names, parameters and mutation. Ordinary pure compiler/SH Lite manifests no longer implicitly enable unsafe.
- The NIR verifier checks contiguous function coverage and valid operands; native pre/post-optimization checks also require register definitions inside their function. This is not yet full dominance or translation verification.
- REV: exact effect-family classification, static call/atomic/volatile order fingerprint, pure canonical NQREV3 journal writer, HMAC proof and verification cursor. Independent SHA-256/HMAC fixtures check canonical bytes, rejection and exhaustion. Native transparent recording remains explicitly unsupported: journal helpers are not equivalent to automatic instrumentation.
- ROC: exact program-wide capability contracts, denied unrecognized effects, malformed fields and undeclared stdout, no partial success on unsupported runtime quota directives. Capability proof is not resource metering or a sandbox for foreign code.
- LSE: checked fixed-width scalar schema evolution, explicit typed scalar defaults, no unbound migration-marker override, non-overlapping packed state migration preserving input and not writing on preflight rejection. No claim of recursive schema evolution, persistent atomic deployment or database rollback.
- TIB: complete pointer parameter and return annotation parsing and exact foreign capability names; interprocedural stack/aggregate escape checks and per-parameter foreign capture propagation. Conservative tracking of known owned foreign results rejects double transfer, use after transfer, aliases and unknown ownership in safe mode. Branch/loop and memory-alias limitations are fail-closed restrictions, not proof of arbitrary foreign code or fully general ownership. A foreign annotation is a trust boundary; it does not verify the linked implementation or establish allocation/deallocator correctness.
- Native x64 now distinguishes synthetic zero initialization from real external zero-argument calls. C11 and LLVM use an explicit initializer marker; AArch64 scalar initializer is explicit and unsupported aggregate initializers reject. Real C allocation/borrow/transfer fixtures exercise the actual call.
- HTTP runtime and native preview reject ambiguous request lines, header framing, duplicate routing/framing headers, invalid Host, overflow and over-limit inputs. Sanitizer and executed native web security tests are qualified separately from full production deployment.

## Evidence and acceptance

The development-only workflow `.github/workflows/production-qualification.yml` executes native Linux, AArch64 via QEMU, SH Lite, LLVM and C11, compiler adversarial failures, reproducible Stage-4/5, raw native/foreign tests and actual sanitized HTTP/preview request tests. It has read-only repository permissions and no release job.

Earlier combined candidate [d1728026](https://github.com/EMN90909/Noqeri/commit/d1728026c0114afefef52a4c8d09d86e9d3a6ab8) passed both jobs in [run 53053832233](https://github.com/EMN90909/Noqeri/actions/runs/53053832233). Later ownership and initializer changes need their own exact-revision qualification; do not apply earlier CI conclusions to them.

Remaining production gates: automatic native REV interception and authenticated replay across actual effects, runtime ROC budgets in allocator/scheduler and OS boundaries, recursive/persisted LSE migration and transaction recovery, complete TIB/Leash alias and ABI qualification, general NIR dominance and optimizer translation validation, native SDK/Sira and package integration without the C++ oracle, target-specific platforms, complete ingress/TLS/multi-host sessions and operational load/security qualification. CI successes qualify the executed subsets, not these open guarantees.
