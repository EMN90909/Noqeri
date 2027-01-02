# Guarantee status and evidence

This is the entry point for safety, portability and performance claims.
**Source implementation, an executable regression, and full qualification are
different things.** Noqeri is evolving; this is not a proof of memory safety
for arbitrary programs or a claim of equivalence of every backend.

Snapshot baseline: [main e471718](https://github.com/EMN90909/Noqeri/commit/e47171803985bf419bd6e3a4cfe496e39514d75d), 2026-12-30. The evidence added
with this documentation/test change is against that compiler source. The
separate [follow-up development branch](https://github.com/EMN90909/Noqeri/tree/dev/nir-hardening-followup-20261230)
is **not merged** as of that snapshot and is not part of a published SDK.

| Area | Status on baseline main | Evidence and boundary |
| --- | --- | --- |
| Native compiler bootstrap | Verified, Linux x86-64 | Stage-4 and Stage-5 byte-identical; pinned Stage-2 native seed; zero GC symbols checked. Does not imply all host OSes can build the compiler independently. |
| Leash CFG verification | Verified for tested intraprocedural cases; incomplete | Large CFG and volatile/alias regressions in `tests/nir_analysis_hardening.noqeri`; direct, copied, branch and loop-local escape rejection in `tests/compiler_adversarial.py`. Full parameter-sensitive interprocedural and memory-cell provenance is not guaranteed. |
| Explicit unsafe | Verified for ordinary tested source commands; manifest gap | `tests/p0_security_and_backend_test.sh` and adversarial cases. Main SHLite manifest implicitly grants unsafe; follow-up branch has explicit permission regression. Do not treat all main entrypoints as equivalent. |
| Continuity ROC | Verified subset | Declared/undeclared capabilities, indirect/unknown effects, foreign capability propagation, and static compile-time `mem=`/`tasks=`/resource-release budgets enforced across all native entry points. Static verification, not an OS runtime sandbox. |
| Continuity LSE | Verified subset | Dynamically-scaled versioned records (scalar, nullable, pointer, slice, fixed array, named record), cross-release `--schema-lock` comparison, `fn=` migration presence check, and transactional migration/rollback execution test. |
| Continuity TIB | Verified subset | Dynamically-scaled pointer/return ownership annotations, declared foreign capabilities, and compiled C/Rust/Zig aggregate struct ABI fixtures. Does not formally verify internals of external foreign binaries. |
| REV | Verified subset | Effect declaration checks, preservation/order, hosted concurrent record/replay (`selfhost_app_rt.c`), and standalone zero-libc `build-exe --rev` NQREV3 journal record/replay with fail-closed I/O and tamper rejection. Uninstrumented executables fail closed. |
| NIR optimization | Verified subset, experimental proof tooling | Seeded independent-oracle cases cover arithmetic, arrays, branches, loops, aliasing and traps. This is regression testing, not a formal translation proof. |
| SH Lite | Restricted verified subset | Two reproducible native differential seeds and rejection parity; shared frontend/analysis means the paths are not fully independent. Unsupported constructs and targets must fail closed. |
| Native x86-64 / Linux AArch64 | Qualified tested execution | Linux x64 native and ARM64 QEMU in [run 52759575602](https://github.com/EMN90909/Noqeri/actions/runs/52759575602); no claim of parity on all hardware. |
| Windows and macOS | Partial | Baseline C11/LLVM test execution on Windows x64, macOS Intel and Apple Silicon in the preceding qualification. Direct native scalar leaf tests are on the development branch only; no general native ABI qualification. |
| FreeBSD, Android, microcontrollers | Experimental / unqualified on main | Follow-up branch has FreeBSD x64 VM, Android x64 emulator, and Cortex-M3 LLVM/QEMU evidence, not a general platform guarantee. Physical hardware, Android ARM64 execution and direct Thumb machine code remain open. |
| Backend/web and data | Scope-specific | See [web readiness](WEB_PRODUCTION_READINESS.md), [platform matrix](PLATFORM_SUPPORT.md), and workload-specific execution and failure tests. Performance varies by workload. |

## Known open gates, not silently treated as failures fixed

- Main integration [run 52772429550](https://github.com/EMN90909/Noqeri/actions/runs/52772429550)
  failed the Linux NQRI source-to-ELF smoke test (unresolved `nq_sys_mmap`)
  and the Windows seed-hash validation. A newer exact-revision run is required
  to close these gates.
- Prior [same-host development benchmark](https://github.com/EMN90909/Noqeri/actions/runs/52778442966)
  showed sorting about 2x slower than pre-hardening. Other workloads were close
  to the preceding main baseline. The raw local evidence in
  [benchmarks](../benchmarks/README.md) is not a substitute for same-runner
  comparison of releases.
- Full interprocedural ownership, memory-cell provenance, native foreign
  object relocation/unwinding, target-specific ABI and physical MCU execution
  remain separate work. No data race freedom claim for arbitrary unsafe or
  foreign code.

## Reproduce the new evidence

From the repository root on Linux x86-64:

```sh
bash scripts/bootstrap-native.sh
S="$PWD/build-selfhost-native/noqeri-stage4-native"
L="$PWD/build-selfhost-native/noqeri-shlite"
"$S" build-exe --unsafe tests/nir_analysis_hardening.noqeri -o /tmp/nir-analysis
/tmp/nir-analysis
python3 tests/compiler_adversarial.py --compiler "$S" --lite "$L"
python3 tests/nir_optimizer_differential.py --compiler "$S" --lite "$L" --clang clang --seed 9137
python3 tests/nir_optimizer_differential.py --compiler "$S" --lite "$L" --clang clang --seed 20261230
bash tests/continuity/continuity_test.sh "$S"
python3 tests/benchmark_evidence_test.py
```

A compile failure is counted only if it is the expected safety diagnostic and
no output artifact exists. Executable checks must match an independent oracle;
a crash is not a passing compile rejection. Install Clang for LLVM execution.
Locally the two seeds ran through NIR, standalone SH Lite and emitted C11;
LLVM execution is a separate CI gate. See [research and validation](experiments/EFFECTS_AND_TRANSLATION_VALIDATION.md).
