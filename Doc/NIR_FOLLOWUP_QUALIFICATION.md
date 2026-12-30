# NIR follow-up security and execution gates (unreleased)

## Manifest privilege boundary

Both pure native CLIs (full and standalone SH Lite), the independent NQRI
bootstrap runner and hosted native object CLI now preserve explicitly parsed
unsafe permission. Ordinary `compile-manifest` and `compile-manifest-exe` do
not auto-enable it. Repeated `--unsafe` is idempotent. Pinned bootstrap scripts
pass `--unsafe` explicitly; subsequent native compiler-only stages also pass
`--trusted-bootstrap`, accepted only with explicit unsafe, executable manifest
compilation, and either compiler source manifest path under the provided root.
The pinned historical Stage-2 executable remains an internal seed, not a
user-facing safe compiler. The extra conservative lifetime pass is excluded
only from those explicitly trusted bootstrap stages; the prior direct Leash
verifier still runs.

`tests/nir_manifest_unsafe_test.sh` checks both object and executable manifest
commands against unscoped raw dereference (must fail -209 without creating an
artifact), lexical unsafe, explicit unsafe, and repeated flags. It also checks
that arbitrary manifests cannot use the bootstrap exception and exercises the
separate NQRI CLI.

## Interprocedural lifetime boundary

The pure Noqeri `leash_interproc.noqeri` pass propagates may-local/borrowed
provenance and return/capture dependencies to a fixed point through internal
calls before optimization. It rejects local addresses escaping via identity
returns, multi-hop returns, captured arguments, and raw pointer storage into
unproven external memory. Potential pointer-bearing local cells are tracked
conservatively. Verified direct local storage is distinguished from ambiguous
memory. Unknown foreign capture is denied in default mode; the explicit global
unsafe opt-in permits the foreign call boundary, not known internal escapes.
This is intentionally conservative and may reject safe programs. It is NOT a
complete field-sensitive, per-parameter, interprocedural ownership theorem.
Arbitrary integer/pointer laundering, precise borrow alias relationships and
foreign implementation behavior still require explicit contracts/verification.

The interprocedural fixture checks a valid borrowed-pointer call plus identity,
multi-hop, capture and memory-cell escape rejection for both native profiles;
it runs negative cases before x64, ARM64, LLVM and C11 generation.

## Native portability without pretending source equals execution

`native_leaf_object.noqeri` packages real direct NIR scalar machine code from
the existing emitters, not C11 or LLVM output. It intentionally supports one
relocation-free normal-return integer function with up to four 64-bit scalar
parameters. Windows x64 uses a Win64-to-SysV integer-register adapter (no native
unwind qualification), macOS Intel/Apple Silicon use Mach-O, FreeBSD x64 and
Android x64/ARM64 use ELF objects. Runtime calls, data/external relocations,
aggregate calling conventions and multi-function modules are rejected; general
native Windows/macOS executables and compiler-host support are still open.
The native leaf host tests assert two independently computed outputs (46,113)
on actual desktop runners / FreeBSD VM / Android emulator. Android ARM64
object generation alone is not an execution result.

The separate Cortex-M3 job emits **NIR -> LLVM** for thumbv7m-none-eabi,
links a freestanding startup, and runs it in QEMU system emulation. This is
not a direct Thumb native encoder, silicon timing or physical HIL result.
Native Cortex-M3 emission stays fail-closed. Other MCU, OpenBSD and physical
board qualification are still open.

## Performance

The development CI uses `tests/nir_same_host_benchmark.py` to build exact
pre-hardening (45fe570), pre-followup main (b3aa0cd) and candidate compilers,
compare identical benchmark source/checksums with GCC -O3 and NIR LLVM -O3
on the same runner, and retain JSON with compile/execute wall-time samples,
medians and artifact hashes. Only matching independently checked outputs
are compared. This is evidence for the measured workloads, not a claim of
universal superiority.

Local exploratory measurement (Linux x86-64 AMD EPYC 9V74, 9 reported CPUs,
GCC 14.2, llvmlite LLVM 22.1 O3 + GCC link, five shuffled process runs):
all five NIR candidate machine objects were byte-identical to pre-follow-up
main; output checksums agreed across all five implementations. Process timings
(ms) were noisy, so differences within identical emitted objects must not be
called code-generation regressions or wins:

| Workload | Before hardening NIR | Main NIR | Follow-up NIR | LLVM O3 | GCC O3 |
|---|---:|---:|---:|---:|---:|
| modulo heavy | 25.53 | 27.89 | 26.60 | 99.34 | 76.57 |
| matrix heavy | 35.48 | 30.91 | 38.79 | 51.16 | 22.78 |
| sort heavy | 16.45 | 22.87 | 27.10 | 11.39 | 7.69 |
| image heavy | 3.80 | 3.93 | 4.08 | 5.90 | 4.05 |
| bandwidth | 27.86 | 26.38 | 29.99 | 53.10 | 36.76 |

The local candidate was built before the Cortex-M3 descriptor-only addition;
the exact final candidate is additionally gated by CI. Sort remains a
performance weakness relative to GCC/LLVM, and compilation cost must be
measured against the extra analysis. No release or version bump.
