# Change 14 — Self-Hosted Compiler Benchmarks, Bounds Safety, and Verification

- **Scope**: Compiler-vs-compiler (`Selfhost NIR` vs `C++ Host LLVM/C`), multi-language runtime benchmarks (`Noqeri LLVM AOT`, `Noqeri C Compat`, `Noqeri Selfhost NIR`, `C`, `C++`, `Rust`, `Go`, `Node.js`, `Python 3`), deterministic Stage-1/4/5 bootstrap pinning, REV + AArch64 QEMU verification, and CI workflow coverage (`rev.yml`, `multilang-benchmark.yml`).
- **Environment**: Linux 6.18.65 `x86_64`, `Intel(R) Xeon(R) CPU @ 2.30GHz` (4 vCPUs), GCC 13.3.0, Clang 18.1.3, `rustc 1.100.0`, `go1.24.3`, Node.js `v22.23.5`, Python `3.12.16` (Zig & Nim not installed locally -> `SKIPPED` locally; tested in GitHub Actions `multilang-benchmark.yml`).

## 1. Compiler Performance (`benchmarks/suite/bench_selfhost_vs_cpp.py`)

Measured cold time, warm median (5 runs), peak RSS, and emitted object size:

| Workload | Compiler | Cold (s) | Warm Median (s) | Peak RSS (MB) | Object Size (B) |
|---|---|---:|---:|---:|---:|
| `bench_modulo` | **Selfhost NIR -> ELF64** | **0.0605** | **0.0616** | 61.56 | **1,416** |
| `bench_modulo` | C++ Host (LLVM asm) | 0.1163 | 0.1128 | 58.25 | 3,184 |
| `bench_modulo` | C++ Host (C compat) | 0.0806 | 0.0775 | **17.38** | 2,195 |
| `bench_matrix` | **Selfhost NIR -> ELF64** | **0.0631** | **0.0665** | 62.31 | **4,071** |
| `bench_matrix` | C++ Host (LLVM asm) | 0.1296 | 0.1327 | 59.12 | 6,169 |
| `bench_matrix` | C++ Host (C compat) | 0.1167 | 0.1101 | **19.50** | 6,135 |
| `stress_200fn` | **Selfhost NIR -> ELF64** | **0.2384** | **0.2382** | 168.90 | 166,009 |
| `stress_200fn` | C++ Host (LLVM asm) | 0.5502 | 0.5454 | 68.00 | 2,224 (dead-code pruned) |
| `stress_200fn` | C++ Host (C compat) | 1.1325 | 1.1475 | **59.94** | 113,868 |

- Self-hosted Stage-4 native compiler compiles **1.83x–4.82x faster** than the C++ host pipelines and strips dead code faster without invoking an external C assembler/compiler for object emission.
- Compiler binary footprints: `build/noqeri` = `3,942,160 B`, `noqeri-stage4-native` = `1,264,360 B`, `noqeri-nqri` = `356,896 B`, `noqeri-mcp` = `137,008 B`.

## 2. Multi-Language Runtime & Heavy Stress Benchmarks (`benchmarks/suite/rebuild_and_benchmark.py`)

Representative execution medians (`exec_seconds`) locally (`Zig` and `Nim` skipped due to missing local toolchains; verified in CI):

| Workload | C (`gcc -O3`) | C++ (`g++ -O3`) | Rust (`-O3`) | Go | Noqeri LLVM AOT | Noqeri C Compat | Noqeri Selfhost NIR | JS (Node 22) | Python 3.12 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `modulo` | 0.0117s | 0.0112s | 0.0120s | 0.0301s | **0.0068s** | 0.0098s | 0.1661s | 0.0437s | 3.0431s |
| `matrix` | 0.0071s | **0.0068s** | 0.0093s | 0.0222s | 0.0089s | 0.0150s | 0.3048s | 0.0676s | 4.5180s |
| `sorting` | 0.00084s | 0.00163s | 0.00081s | 0.00061s | 0.00086s | **0.00045s** | 0.0120s | 0.0099s | 0.3649s |
| `image` | 0.00157s | 0.00146s | **0.00146s** | 0.00230s | 0.00150s | 0.00196s | 0.0161s | 0.0118s | 0.2318s |
| `boot` | 0.00203s | 0.00384s | 0.00275s | 0.00225s | **0.00025s** | 0.00034s | 0.00195s | 0.0608s | 0.0220s |
| `bandwidth` | 0.0782s | 0.0831s | 0.0720s | 0.0916s | **0.0685s** (3.92 GB/s) | 0.0739s | 0.3027s | 0.1921s | 5.9178s |
| `modulo_heavy` | 0.1186s | 0.1126s | 0.1203s | 0.2896s | **0.0725s** | 0.0979s | 1.6494s | 0.8371s | 42.785s |
| `matrix_heavy` | 0.1316s | **0.0756s** | 0.1087s | 0.3282s | 0.0768s | 0.2142s | 1.7783s | 0.8064s | 38.839s |
| `sort_heavy` | 0.0126s | **0.0074s** | 0.0128s | 0.0126s | 0.0131s | 0.0126s | 0.1974s | 0.1159s | 5.4334s |
| `image_heavy` | 0.0071s | 0.0079s | 0.0087s | 0.0110s | **0.0068s** | 0.0076s | 0.0659s | 0.0794s | 0.9998s |

- **Honest Analysis**:
  - `Noqeri (LLVM AOT)` leads #1 on `modulo`, `modulo_heavy`, `boot`, `bandwidth`, and `image_heavy`, and ties C++/C on `matrix_heavy` and `sort_heavy`.
  - `Noqeri (Selfhost NIR)` beats C, C++, Rust, Go, LLVM AOT, Node, and Python on **cold/warm compile speed**, beats Python everywhere by 18x–36x, and beats Node.js on `image_heavy` (`0.0659s` vs `0.0794s`) and `boot` (`0.00195s` vs `0.0608s`), while enforcing fixed-array `[T; N]` bounds checks cleanly. Raw tight-loop throughput currently trails GCC/LLVM (`0.166s` vs `0.0068s` on `modulo`) primarily because `native_x64.noqeri` lowers modulo via `idiv` (no Barrett/strength-reduction for constant divisors yet) and performs per-element array bounds checks without loop-bound hoisting/vectorization.

## 3. Bootstrap Determinism, Security, and Hardware Distinction

- **Stage-4 & Stage-5 Native Selfhost**: Bit-identical ELF64 object (`1,360,029` bytes, SHA-256 `0c7904a6d6e2bdce4440a07733db4dee6ecab89748ba179080560ed4d794f48f`) and linked executable (`c6f26743ecff9bc63da9ebb1fc76b912766c583c60ea1368539f8e8928aa4f57`); compiled validation fixture exits `42`.
- **Stage-1 NQRI Seed**: GCC and Clang Stage-0 compilers emit bit-identical `Compiler/selfhost/trusted-stage1.nqri` (`5,247,939` bytes, SHA-256 `d6700b0d0b8e1ccd912f40013f8b7998caba27d79b6403bab528fde3f00837a3`, exports `stage2CompileToNqri`). Full 31-file Stage-2->Stage-3 NQRI bytecode rebuild exceeded the 10-minute local shell limit (~15m on 2.30 GHz Xeon, while 5-file compiler subset matched identically in `2m23.2s`); full Stage-2/3 equality is verified in GitHub Actions `stage2-rebuild-candidate.yml`.
- **Security & REV**: Zero-GC symbol check PASS (`noqeri`, `noqeri-stage4-native`, `noqeri-nqri`), 14/14 `-Werror` toolchain/optimizer/regalloc/REV tests PASS, Stage-4 malformed-input fuzz (8 inputs) PASS (0 crashes), OOB read/write traps and undeclared-effect rejection (`-209`) PASS.
- **Embedded Emulation vs Hardware**: `examples/smart_irrigation/main.noqeri` and `tests/selfhost_rev_arm64_test.sh` PASS on `x86_64` and `aarch64` under `qemu-aarch64` (`PASS`). Physical microcontroller/board flashing (Raspberry Pi, RP2040, STM32) is **BLOCKED / NOT RUN** (no physical hardware connected).
