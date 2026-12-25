# 23. README CI Benchmark Update (Run 51836484928) and Stage-1 Parity Auto-Pin Rebase Fix

## Summary
- **README Benchmark Update (`README.md`)**:
  - Updated GitHub Actions Multi-Language Benchmark table to verified CI Run `51836484928` (`f2e6fd1`, `AMD EPYC 7763`, 4 vCPUs), including `Noqeri (C Compat)`, `C++ (g++ -O3)`, `Noqeri (LLVM AOT)`, `Noqeri (Selfhost NIR)`, `C (gcc -O3)`, `Rust (rustc -O3)`, `Zig (-OReleaseFast)`, `Go`, `Nim`, `JavaScript (Node.js)`, and `Python`.
  - Updated local `--suite extended` `Noqeri (Selfhost NIR)` row to match the verified local run (`boot=0.001700 s`, `bandwidth=0.077446 s`, `modulo_heavy=0.144852 s`, `matrix_heavy=0.092524 s`, `sort_heavy=0.026665 s`, `image_heavy=0.010049 s`).
- **Stage-1 Parity Auto-Pin Rebase Fix (`.github/workflows/stage2-rebuild-candidate.yml`)**:
  - Added `--autostash` to `git rebase origin/main` in the `Pin only independently reproduced and self-rebuilt Stage-1` step so unstaged runner files no longer abort the fast-forward pin update.

## CI Status on `f2e6fd1`
- `GitHub Actions multi-language benchmark` (`Run 51836484928`): **PASSED** (11m47s).
- `Graphics compiler platform portability` (`Run 51836485041`): **PASSED** (10m12s).
- `LLVM AOT benchmark and ThinLTO gate` (`Run 51836484999`): **PASSED** (1m40s).
- `Compiler & Build Speed` (`Run 51836484913`): **PASSED** (39s).
- `Stage-2 NQRI source execution parity` (`Run 51836485008`): **PASSED**.
- `Beginner growable scalar lists native and NQRI qualification` (`Run 51836485007`): **PASSED**.
- `Native typed arithmetic and bounds qualification` (`Run 51836484996`): **PASSED**.
- `Native web without Node or JavaScript` (`Run 51836484905`): **PASSED**.
