# Flagship qualification and matched workload benchmark (2026-12-31)

## Recorded multi-language baseline (main 55d5e37, Dec 30)

Source: [CI run 52822326736](https://github.com/EMN90909/Noqeri/actions/runs/52822326736) and [raw JSON archive](https://github.com/EMN90909/Noqeri/actions/runs/52822326736/artifacts/18271806613). The entire archive was downloaded and parsed. All 80 requested implementation/workload rows pass the checksum oracle (114 passed including additional languages). The tables below are extracted, not estimates. These baseline timings do not represent a later compiler build.

Ubuntu 24.04 x86-64, AMD EPYC 7763, four reported vCPUs; GCC 13.3.0, Clang 18.1.3, Rust 1.100.1, Zig 0.13.0, Node 22.23.5 and Python 3.12.3. C and Rust use optimized native CPU flags, Zig ReleaseFast, SH LLVM emitted IR linked by Clang -O3, and NIR/SH Lite use their native emitters (linked runtime where needed). Benchmark checksums are matched; JS Number and native integer representations differ. Zig ReleaseFast and compiler-specific bounds/overflow behavior are not identical safety settings.

Compile: one warmup and three measured runs. Execution: normally two fresh-process warmups and five measured runs, with workload-language-specific count overrides in the raw report. Median reported kernel time except boot uses process wall time. RSS is median per-process peak (ru_maxrss), in MiB below; not total allocated bytes. Warm-up table is first discarded fresh-process wall sample, not an in-process JIT stabilization measurement. Bandwidth is logical 256 MiB traffic divided by measured kernel time, not direct memory-controller counters. GCC column compiles equivalent C, not Noqeri NIR.

### Execution time (milliseconds; lower is better)



| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| boot | 0.164 | 0.159 | 0.585 | 0.544 | 0.709 | 0.209 | 26.773 | 16.072 |
| bandwidth | 37.834 | 37.781 | 46.444 | 45.301 | 40.495 | 40.848 | 99.163 | 2187.444 |
| modulo | 2.324 | 2.337 | 9.221 | 6.373 | 6.102 | 3.657 | 19.026 | 1214.457 |
| matrix | 24.654 | 24.713 | 6.224 | 4.235 | 4.303 | 3.805 | 32.353 | 1778.860 |
| sorting | 1.439 | 1.436 | 0.507 | 0.355 | 0.665 | 0.466 | 4.036 | 145.409 |
| image | 1.090 | 1.085 | 0.946 | 0.918 | 0.904 | 0.893 | 5.352 | 93.909 |
| modulo_heavy | 23.068 | 22.998 | 92.672 | 62.711 | 60.610 | 36.333 | 937.361 | 12480.573 |
| matrix_heavy | 31.898 | 32.211 | 47.817 | 36.804 | 33.252 | 29.569 | 304.990 | 15227.525 |
| sort_heavy | 21.890 | 21.760 | 7.819 | 5.596 | 10.099 | 7.042 | 47.154 | 2449.946 |
| image_heavy | 4.390 | 4.292 | 4.299 | 4.105 | 4.128 | 4.255 | 36.737 | 367.900 |

### Runtime peak RSS (MiB; lower is better)

| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| boot | 1.10 | 1.10 | 1.53 | 1.23 | 1.86 | 1.10 | 41.81 | 10.03 |
| bandwidth | 65.10 | 65.10 | 65.42 | 65.10 | 65.93 | 64.15 | 113.07 | 74.50 |
| modulo | 1.54 | 1.54 | 1.86 | 1.54 | 2.06 | 1.10 | 48.48 | 10.16 |
| matrix | 2.67 | 2.67 | 3.36 | 3.04 | 3.43 | 1.67 | 51.58 | 13.79 |
| sorting | 1.54 | 1.54 | 1.98 | 1.54 | 2.04 | 1.10 | 47.93 | 10.19 |
| image | 3.10 | 3.10 | 3.96 | 3.54 | 3.95 | 2.15 | 50.79 | 20.16 |
| modulo_heavy | 1.54 | 1.54 | 1.86 | 1.54 | 2.05 | 1.10 | 49.27 | 10.17 |
| matrix_heavy | 7.17 | 7.17 | 7.44 | 7.09 | 7.97 | 6.17 | 53.57 | 24.40 |
| sort_heavy | 1.66 | 1.66 | 1.98 | 1.66 | 1.97 | 1.10 | 48.45 | 10.46 |
| image_heavy | 9.10 | 9.10 | 9.41 | 9.10 | 9.93 | 8.16 | 51.85 | 50.22 |

### First discarded process warm-up wall time (ms)

| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| boot | 0.166 | 0.163 | 0.617 | 0.541 | 0.791 | 0.247 | 26.133 | 16.854 |
| bandwidth | 38.472 | 39.576 | 46.280 | 46.232 | 41.600 | 41.417 | 119.308 | 2181.887 |
| modulo | 2.914 | 2.916 | 9.863 | 7.185 | 6.855 | 3.958 | 1280.744 | 1225.498 |
| matrix | 25.337 | 25.411 | 6.994 | 5.188 | 5.273 | 4.353 | 63.614 | 1811.218 |
| sorting | 2.004 | 2.012 | 1.230 | 0.961 | 1.487 | 0.738 | 33.531 | 160.143 |
| image | 1.623 | 1.667 | 1.875 | 1.636 | 1.950 | 1.370 | 33.519 | 114.954 |
| modulo_heavy | 23.697 | 23.571 | 92.995 | 62.968 | 61.524 | 36.927 | 939.344 | 12548.061 |
| matrix_heavy | 32.666 | 32.198 | 50.699 | 36.929 | 35.073 | 29.596 | 309.779 | 16017.709 |
| sort_heavy | 22.274 | 22.408 | 8.793 | 6.096 | 10.969 | 7.758 | 46.373 | 2545.290 |
| image_heavy | 4.990 | 4.979 | 5.281 | 4.998 | 5.405 | 4.782 | 36.323 | 401.526 |

### Compile + link median wall time (ms)

| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| boot | 0.72 | 0.69 | 132.20 | 35.87 | 64.23 | 6552.40 | N/A | N/A |
| bandwidth | 92.06 | 92.82 | 212.60 | 60.67 | 92.77 | 7270.77 | N/A | N/A |
| modulo | 91.66 | 91.64 | 2403.08 | 44.39 | 75.68 | 7213.01 | N/A | N/A |
| matrix | 93.58 | 95.28 | 200.05 | 58.45 | 99.80 | 7317.19 | N/A | N/A |
| sorting | 93.47 | 93.89 | 171.71 | 54.18 | 87.36 | 7280.03 | N/A | N/A |
| image | 92.28 | 92.05 | 187.51 | 47.82 | 94.09 | 7157.08 | N/A | N/A |
| modulo_heavy | 92.76 | 91.87 | 2422.94 | 44.61 | 75.67 | 7292.35 | N/A | N/A |
| matrix_heavy | 93.60 | 93.32 | 196.14 | 60.55 | 101.54 | 7384.82 | N/A | N/A |
| sort_heavy | 92.70 | 92.54 | 191.49 | 48.93 | 87.42 | 7335.12 | N/A | N/A |
| image_heavy | 92.84 | 92.79 | 188.51 | 51.77 | 96.93 | 7322.18 | N/A | N/A |

### Compile peak RSS (MiB)

| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| boot | 1.79 | 1.43 | 91.71 | 22.86 | 82.54 | 159.40 | N/A | N/A |
| bandwidth | 27.91 | 27.99 | 91.91 | 29.21 | 103.64 | 165.38 | N/A | N/A |
| modulo | 27.79 | 27.74 | 130.99 | 26.70 | 94.18 | 164.97 | N/A | N/A |
| matrix | 27.91 | 27.91 | 91.90 | 29.62 | 104.20 | 164.99 | N/A | N/A |
| sorting | 28.03 | 27.83 | 91.86 | 27.61 | 98.04 | 165.52 | N/A | N/A |
| image | 28.07 | 28.05 | 91.90 | 28.48 | 103.84 | 164.32 | N/A | N/A |
| modulo_heavy | 27.96 | 28.05 | 130.67 | 26.91 | 94.61 | 165.18 | N/A | N/A |
| matrix_heavy | 28.55 | 28.74 | 91.93 | 30.14 | 106.17 | 165.23 | N/A | N/A |
| sort_heavy | 28.48 | 28.64 | 91.92 | 27.75 | 96.22 | 165.55 | N/A | N/A |
| image_heavy | 28.49 | 28.57 | 91.87 | 29.68 | 105.87 | 165.32 | N/A | N/A |

### Logical bandwidth (GB/s; higher is better)

| Workload | NIR | SH Lite | SH LLVM | GCC C | Rust | Zig | Node.js | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| bandwidth | 7.10 | 7.11 | 5.78 | 5.93 | 6.63 | 6.57 | 2.71 | 0.12 |

### Findings

- NIR leads the requested paths on boot (0.164 ms), modulo (2.324 ms) and memory bandwidth (7.10 GB/s; SH Lite 7.11). Zig is close and has lower peak RSS for several tasks.
- Small matrix NIR 24.654 ms is 5.82× slower than GCC C (4.235 ms). Heavy sorting NIR 21.890 ms is 3.91× slower than GCC C (5.596 ms), and 2.80× slower than SH LLVM (7.819 ms).
- Heavy matrix NIR 31.898 ms is close to Rust (33.252 ms), ahead of GCC C (36.804 ms), slower than Zig (29.569 ms). Heavy image is close across native implementations.
- A tiny boot process uses ~1.10 MiB RSS for NIR and Lite, versus ~41.81 MiB for Node and ~10.03 MiB for CPython. The 64 MiB bandwidth workload dominates runtime RAM for all native paths.
- GCC wins several compile pipelines even though NIR emits direct native code; pure boot is exceptionally fast. SH LLVM compile cost includes Clang and linking. No broad speed superiority is claimed.

Reproduce: `bash scripts/bootstrap-native.sh` then `NOQERI_BIN=/nonexistent-cpp-retired NOQERI_SELFHOST_BIN="$PWD/build-selfhost-native/noqeri-stage4-native" NOQERI_SHLITE_BIN="$PWD/build-selfhost-native/noqeri-shlite" python3 benchmarks/suite/rebuild_and_benchmark.py --skip-missing --suite all --json /tmp/noqeri-bench.json`.

## Flagship functional qualification

The new negative cases reproduce acceptance bugs against the preceding main compiler. ROC incorrectly accepted capabilities from strings or block comments, unknown tokens and duplicate declarations. LSE failed to compare reversed schema versions or recognize tab/inline field delimiters, and accepted migration markers hidden in strings/block comments. TIB reused another declaration's annotation, counted fake ownership substrings, and skipped multiline/tab-separated signatures. The candidate rejects all 14 newly demonstrated bypasses. The added checks run through check, compile and build-exe for both full and standalone SH Lite compilers. Valid split ABI attributes and ownership declarations are tested as positive controls.

Native REV previously returned code zero and produced **no trace** for record/replay of an uninstrumented executable. This is now a fail-closed unsupported-path diagnostic, **not a completed native journal implementation**. Five entrypoint regression checks reject without executing or generating an output artifact.

Fresh Linux x86-64 execution:
- Hosted REV runtime: record/replay, no silent live fallback, redaction, fork/diff, proof/lock, tamper and divergence passed.
- Hosted REV language core: passed; expected trace exhaustion/divergence rejected.
- Hosted REV security/migration: opaque C/C++ boundary, ChaCha20-Poly1305 AEAD, nested redaction, hash, tenancy, retention/deletion, version migration, CSPRNG nonces, trailing-byte rejection and cursor-on-error passed.
- Hosted REV stress: 10,000 records 61 ms; binary write/read/integrity verification 54 ms; 10,000 replay events 46 ms; four concurrent 1,000-event sessions 20 ms. These separate local measurements are not the Azure benchmark results.
- Native REV: typed effect permissions, two distinct sensor calls (sum 30), cryptographic known-answer tests, embedded ring, read/write bounds traps passed. AArch64 ELF/relocation inspection passed, QEMU not installed locally.
- REV-Embedded irrigation simulated hardware: passed with 808-byte trace and 136-byte wire representation; output suppression tested, no physical hardware claim.
- ROC/LSE/TIB + C11 checked arithmetic and formatter: entire existing integration suite passed (20 named PASS checks). Actual C library call returned 100.
- Additional compiler tests: 162 expected rejection decisions, zero failures; two executed positive controls and ten positive source controls. Five fail-closed journal paths passed.

All 30 direct code-generation comparisons against preceding main (10 workloads × NIR object, SH Lite object, and SH LLVM IR) were byte-identical. Thus the benchmark's code-generation evidence remains relevant for these exact workloads; compile-time measurements are still from the earlier revision. Cross-platform execution and fresh whole-suite timing should be verified by CI before release.

Remaining scope: resource memory/concurrency enforcement, live state migration and rollback, complete foreign ownership/ABI semantics, automatic native REV journal interception, and actual embedded hardware execution are not qualified by these tests. C11 emission of the allocator-using bandwidth fixture also exposed an independent conflicting malloc/free prototype issue; the GCC C reference benchmark is unaffected. No release is implied.

## Exact candidate local recheck (Dec 31)

AMD EPYC 9V74, Linux x86-64, nine reported CPUs, GCC 14.2.0; separate sequential paired runs on one local host. Candidate/compiler hashes and all original timing/RSS/checksum samples are in [candidate raw evidence](2026-12-31-local-candidate/) and [baseline raw evidence](2026-12-31-local-baseline/). Local checkout paths normalized, measurements unchanged. This is not the CI hardware above. Candidate 30/30 rows passed and preceding compiler 30/30 rows passed. Clang, Rust and Zig were not installed locally; their full comparisons are from the CI run.

| Workload | prior NIR exec ms | candidate NIR exec ms | candidate GCC exec ms | prior NIR compile ms | candidate NIR compile ms |
|---|---:|---:|---:|---:|---:|
| modulo | 2.161 | 2.141 | 6.628 | 78.516 | 80.784 |
| matrix | 22.850 | 23.712 | 2.429 | 78.777 | 89.274 |
| sorting | 1.345 | 1.325 | 0.299 | 77.551 | 81.630 |
| image | 0.688 | 0.662 | 0.571 | 80.139 | 77.802 |
| boot | 0.271 | 0.205 | 0.627 | 0.546 | 0.629 |
| bandwidth | 27.269 | 37.519 | 35.959 | 81.354 | 77.448 |
| modulo_heavy | 22.224 | 22.055 | 65.048 | 76.760 | 77.694 |
| matrix_heavy | 24.492 | 23.747 | 18.327 | 88.046 | 80.561 |
| sort_heavy | 20.316 | 19.996 | 4.609 | 79.147 | 81.973 |
| image_heavy | 2.705 | 2.528 | 2.753 | 83.399 | 78.818 |

Final compiler Stage-4/5 fixed-point SHA-256: `2e141fffeca4bdc11ec033abf126cfb09a1952fe9518788b9fd60e479b1539af`; standalone Lite SHA-256: `217f3a6f3de4d96cce6e60235481cf5584913ec3db36fe5fd1621e7ed8d69a3e`. Zero-GC symbol check passed. The two differential seeds passed 960 executed NIR/Lite/C11 comparisons and eight native/Lite trap checks. LLVM IR byte parity was checked; local Clang execution is not claimed.
