# 29 — README CI Benchmarks (`Run 51983582151`) & `stage2CompileToNqri` AST Arena Fix

## Summary
1. **Updated `README.md` Benchmark Table (`Run 51983582151`, commit `b835606`, `AMD EPYC 9V45 96-Core Processor`, 4 vCPUs)**:
   - Recorded verified GitHub Actions multi-language benchmark timings for **Noqeri (`Selfhost NIR`)**, **Noqeri (`SH LLVM`)**, **Noqeri (`SH Lite`)**, **Noqeri (`LLVM AOT`)**, **Noqeri (`C Compat`)**, C (`gcc -O3`), C++ (`g++ -O3`), Rust (`rustc -O3`), Zig (`-OReleaseFast`), Go, Nim, JavaScript (`Node.js`), and Python.
   - Highlights on `b835606`:
     - `bandwidth`: `Noqeri (SH Lite)` `0.028423 s` (#1 fastest overall) and `Noqeri (Selfhost NIR)` `0.028643 s` (#2 overall, beating Zig `0.030477 s`, Rust `0.031197 s`, C `0.036046 s`).
     - `modulo_heavy`: `Noqeri (SH Lite)` `0.017640 s` / `Noqeri (Selfhost NIR)` `0.017670 s` (2.75x faster than `gcc -O3` `0.048461 s`).
     - `matrix_heavy`: `Noqeri (SH Lite)` `0.021979 s` / `Noqeri (Selfhost NIR)` `0.022569 s` (~2x faster than `0.045764 s` on `4d88e6e`).
     - `image_heavy`: `Noqeri (SH Lite)` `0.003518 s` / `Noqeri (Selfhost NIR)` `0.003586 s` (beating `g++ -O3` `0.003627 s` and `Noqeri (LLVM AOT)` `0.003647 s`).
     - `boot`: `Noqeri (SH Lite)` `0.000111 s` / `Noqeri (Selfhost NIR)` `0.000121 s`.
     - Compile peak RSS: `Noqeri (SH Lite)` `28,864 KB` (lower than `gcc -O3` `31,112 KB`).

2. **Fixed `stage2CompileToNqri` AST Arena Capacity (`Compiler/selfhost/main.noqeri`, `Compiler/selfhost/bootstrap.noqeri`)**:
   - Increased `nodes` array capacity in `stage2CompileToNqri` from `131072` to `262144` so `noqeri-nqri compile-manifest` on `Compiler/selfhost/native-codegen-sources.txt` succeeds without hitting `-120` (`nqParseProgramCapacity`) after adding pure-Noqeri REV, Loom, Leash, Swarm, and AVX2 image vectorization code.
   - Regenerated `Compiler/selfhost/trusted-stage1.nqri` + `Compiler/selfhost/stage1-seed.sha256` and promoted `Compiler/selfhost/trusted-stage2-native.o` + `Compiler/selfhost/trusted-stage2-native.sha256` from verified Stage-4/5 native bootstrap.
