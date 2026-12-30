# Reproducing Noqeri benchmarks

Use the **same runner, same workload and checksum, exact source revision and
compiler flags**. Publish raw samples, including warmups and any missing or
failed implementation; avoid language-wide speed claims from microbenchmarks.

## Run

On Linux x86-64 with GCC, Clang and the installed toolchains to compare:

```sh
bash scripts/bootstrap-native.sh
python3 benchmarks/suite/verify_workload_equivalence.py
NOQERI_BIN=/nonexistent-cpp-retired ZIG_BIN=zig CLANG_BIN=clang \
  python3 benchmarks/suite/rebuild_and_benchmark.py --skip-missing \
  --json /tmp/noqeri-results.json
```

For the small native comparison published here:

```sh
NOQERI_BIN=/nonexistent \
  python3 benchmarks/suite/rebuild_and_benchmark.py --workloads modulo,sorting,boot \
  --implementation 'C (gcc -O3)' \
  --implementation 'Noqeri (Selfhost NIR)' \
  --implementation 'Noqeri (SH Lite)' \
  --json /tmp/noqeri-native.json
```

The harness records exact argv, tool versions, OS/kernel, CPU, logical CPU
count, runner image/run metadata where available, commit and compiler hashes,
input source hashes and expected checksums. Its JSON schema v2 retains each
compile and execution sample rather than only medians. No environment secrets
are exported; only the explicit benchmark override and allowlisted runner
metadata are logged.

## Measurement contract

- Each compiled workload: one compile warmup plus three measured compile
  runs; sum the sequential compile/link wall times; maximum of step peak RSS.
- Each executed workload: two warmups plus five measured runs per default;
  Python heavy/bandwidth uses one warmup and two measured runs, explicitly
  recorded. Every run validates its checksum; a mismatch fails the harness.
- Kernel-reported time when a workload supplies it, else full process wall
  time. Boot always measures process wall time. Raw JSON retains both, so
  compare the same timing boundary. Process startup and timed kernel loops
  are different metrics. Median of each metric, not the fastest result.
- Linux `wait4` peak RSS in KiB; per-process peak, not system-wide combined
  memory. The compile/link memory result does not measure simultaneous
  pipeline memory. Different runners or architectures are not directly
  comparable. A small binary or absence of GC symbols is not proof of lower
  application RSS.
- GCC/G++ typically use `-O3 -march=native`; LLVM emission plus Clang uses
  `-O3 -march=native`; Rust `-C opt-level=3 -C target-cpu=native`; Zig
  ReleaseFast. Actual per-row commands (including Noqeri native default and
  GCC app-runtime linking) override this summary. Language overflow/bounds
  semantics and algorithms can differ; checksum agreement does not prove
  equivalent safety.

## Evidence

- [2026-12-30 local native raw samples](reports/2026-12-30-native-evidence.json):
  nine workload/implementation combinations (modulo, sorting, boot; GCC,
  NIR, SH Lite), exact compiler source revision e471718 and measured host.
  No LLVM result is inferred. The checkout was modified in documentation/test
  and harness files during measurement, not compiler source.
- [Historical reports](reports/README.md): preserve original host details
  and treat historical medians separately from raw current data.
- [GitHub Actions workflow](../.github/workflows/multilang-benchmark.yml):
  uploads per-run raw JSON, not just a chart or headline.
- [Workload sources](suite/), [RSS harness](suite/harness_rss.c),
  [reproducer](suite/rebuild_and_benchmark.py).
