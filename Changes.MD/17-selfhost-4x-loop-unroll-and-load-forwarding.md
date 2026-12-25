# Change 17: Self-Hosted NIR Cross-Branch Load Forwarding, 4x Counted-Loop Unrolling & README Benchmark Update

**Date:** 2026-12-25  
**Scope:** `README.md`, `Compiler/selfhost/optimizer.noqeri`, `Compiler/selfhost/native_x64.noqeri`, `Compiler/selfhost/native_arm64.noqeri`, `Compiler/selfhost/trusted-stage2-native.o`, `Compiler/selfhost/trusted-stage2-native.sha256`

## Summary of Changes

1. **`README.md` (`## Benchmarks`)**:
   - Added `Noqeri (Selfhost NIR)` to the extended benchmark table alongside `Noqeri (LLVM AOT)` and `Noqeri (C Compat)`, replacing the stale `pending equivalence rerun` sort placeholders with verified insertion-sort measurements.
   - Added the verified GitHub Actions `Run 51674193243` (`23b88c9`, `AMD EPYC 7763`, 4 vCPUs) multi-language benchmark table.

2. **Selfhost Register Capacity Expansion (`Compiler/selfhost/native_x64.noqeri`, `Compiler/selfhost/native_arm64.noqeri`)**:
   - Expanded per-program register metadata capacity from `65536` to `98304` (`+50%` headroom) so self-hosting stages can grow without hitting status `-43`.

3. **Dominated Cross-Branch `LoadMemory` Forwarding (`Compiler/selfhost/optimizer.noqeri`)**:
   - Added `nqOptimizerForwardDominatedLoadsWithScratch`, computing per-PC predecessor counts and forwarding `nqNirLoadMemory` across single-predecessor `Branch` fallthroughs (eliminating redundant `arr[k]` memory loads in `while k >= 0 && arr[k] > key { arr[k + 1] = arr[k] }`).
   - Symbolically tracks `Load`, `SliceData`, `Cast`, `Move`, and `PtrAdd` without rewriting `Load(sym)` into cross-block `Move`s so `varReg` hardware register allocation remains intact.

4. **Caller-Saved & `varWeight`-Prioritized Register Allocation (`Compiler/selfhost/native_x64.noqeri`)**:
   - Updated `varSpansCall` to check clobbers against `[varFirstPc..varLastPc]` and the loop region `[firstJumpTargetPc..lastBackedgePc]`, allowing `rsi`/`rdi` allocation for hot loop variables even when `malloc`/`free` appear outside the loop.
   - Prioritized `varWeight` over `varSpansCall` tie-breaking in `calleeCandidates` so depth-3 inner-loop variables are not evicted by depth-1 outer variables.

5. **4x Counted-Loop Unrolling (`Compiler/selfhost/native_x64.noqeri`)**:
   - Added a 4x counted-loop unroller in `nqX64Emit` for pure single-block `while iv < bound` / `while iv <= bound` loops (`iv += 1`, no inner branches/calls), with a scalar cleanup loop for the remaining `0..3` iterations and support for branch-threaded loop headers (`isTarget[pc]`).

## Measured Local Benchmark Impact (`Intel(R) Xeon(R) CPU @ 2.30GHz x4`)

| Workload | Before (`23b88c9`) | After (`task-2275`) | Improvement |
| --- | ---: | ---: | ---: |
| `modulo_heavy` | `0.2477 s` | `0.179310 s` | **-27.6%** (1.61x faster than Go `0.2885 s`) |
| `matrix_heavy` | `0.3350 s` | `0.249109 s` | **-25.6%** (3.29x faster than JS `0.8200 s`) |
| `sort_heavy` | `0.03906 s` | `0.028630 s` | **-26.7%** (4.16x faster than JS `0.1191 s`) |
| `image_heavy` | `0.01556 s` | `0.012303 s` | **-20.9%** |
| `bandwidth` | `0.0947 s` (`2.83 GB/s`) | `0.085785 s` (`3.13 GB/s`) | **+10.6% bandwidth** (faster than Go `2.89 GB/s` & C++ `2.81 GB/s`) |
| `boot` | `0.001865 s` | `0.001787 s` | **-4.2%** (`384 KB` RSS) |

Selfhost NIR vs C++ Host (`bench_selfhost_vs_cpp.py`):
- `bench_modulo`: Selfhost NIR `0.0638 s` cold vs C++ LLVM `0.1114 s` (**1.75x faster compile**)
- `bench_matrix`: Selfhost NIR `0.0668 s` cold vs C++ LLVM `0.1335 s` (**2.00x faster compile**)
- `stress_200fn`: Selfhost NIR `0.2041 s` cold vs C++ LLVM `0.6580 s` (**3.22x faster compile**)

## Verification
- `./build-werror/noqeri check Compiler/selfhost/main.noqeri`: PASS (`modules=31`)
- `scripts/bootstrap-native.sh`: PASS (Stage 4 & Stage 5 bit-for-bit identical `980,905 B`, SHA-256 `562fa1434ef61213d09f989da2d267d2243c33ec506232b3b673ad4fc9035aa7`)
- `Compiler/selfhost/trusted-stage2-native.o` & `.sha256`: promoted and re-verified.
