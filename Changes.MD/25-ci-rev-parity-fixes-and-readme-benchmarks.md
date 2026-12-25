# 25 — CI Workflow Fixes (REV + Stage-2 Parity Candidate) & README Benchmark Update

## Summary
- Updated `README.md` with verified GitHub Actions multi-language benchmark results from Run `51852747093` (commit `daf7401`, `Intel(R) Xeon(R) 6975P-C x4`):
  - **Selfhost NIR**: #1 on `boot` (`0.000100 s`), `bandwidth` (`0.022114 s`, `12.14 GB/s`), and `modulo_heavy` (`0.023597 s`, `2.59x` faster than `gcc -O3`), and faster than `C (gcc -O3)`, `C++ (g++ -O3)`, `Rust (-O3)`, `Go`, and `Nim` on `sort_heavy` (`0.005392 s`).
- Fixed `.github/workflows/rev.yml` Selfhost REV qualification step to exercise `noqeri-stage4-native build-exe --rev`, `rev record`, and `rev replay` on a Selfhost NIR program alongside `examples/smart_irrigation/main.noqeri` and `tests/selfhost_rev_arm64_test.sh`, while retaining C++ REV CLI E2E qualification on `tests/rev_record_replay.noqeri`.
- Fixed `.github/workflows/stage2-rebuild-candidate.yml` pin-push logic to reset dirty working tree files (`git reset --hard HEAD`) before checking/rebasing and skip redundant `git rebase origin/main` when `origin/main` already matches `$GITHUB_SHA`.
