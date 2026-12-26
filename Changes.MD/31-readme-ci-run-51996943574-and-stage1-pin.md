# 31 — README CI Benchmarks (`Run 51996943574`, `07a8447`) & Stage-1 NQRI Pin Sync

## Summary
1. **Updated `README.md` Benchmark Table (`Run 51996943574`, commit `07a8447`, `Intel(R) Xeon(R) 6975P-C`, 4 vCPUs)**:
   - **`Noqeri (Selfhost NIR)`**: `boot` `0.000100 s`, `bandwidth` `0.028326 s` (beats Rust `0.028402 s`, C `0.030646 s`), `modulo_heavy` `0.023524 s` (2.42x faster than `gcc -O3` `0.056989 s`), `matrix_heavy` `0.032812 s` (beats `Noqeri LLVM AOT` `0.034994 s`), `sort_heavy` `0.004375 s` (beats `gcc -O3` `0.005969 s`, `g++ -O3` `0.005884 s`, `rustc -O3` `0.005675 s`), `image_heavy` **`0.002410 s`** (#1 fastest overall).
   - **`Noqeri (SH Lite)`**: **`0.000099 s`** (`boot`), **`0.027807 s`** (`bandwidth`, #1 overall), **`0.023506 s`** (`modulo_heavy`, #1 overall), `0.033203 s` (`matrix_heavy`), `0.004375 s` (`sort_heavy`), `0.002429 s` (`image_heavy`).
   - **Compile Peak RSS (`image_heavy`)**: `Noqeri (Selfhost NIR)` dropped 64.6% from `81,360 KB` to **`28,840 KB`** (lower than `gcc -O3` `30,936 KB`, 3.3x lower than `LLVM AOT` `96,396 KB`, 3.8x lower than `rustc -O3` `108,800 KB`), and `Noqeri (SH Lite)` is `28,892 KB`.
2. **Synced Stage-1 NQRI Pin**:
   - Regenerated `Compiler/selfhost/trusted-stage1.nqri`, `stage1-seed.sha256`, `trusted-stage1.sha256`, and `stage1-seed.json` to match `07a8447` selfhost sources.
