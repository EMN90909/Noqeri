# 15 — Self-Hosted NIR Optimizer & x86-64 Codegen Parity Optimizations

Date: 2026-12-24
Scope: `Compiler/selfhost/optimizer.noqeri`, `Compiler/selfhost/native_x64.noqeri`, `Compiler/selfhost/trusted-stage2-native.{o,sha256}`

## Root Causes Identified

Profiling and disassembling the Stage-4 self-hosted NIR ELF64 compiler (`noqeri-stage4-native`) against `Noqeri (LLVM AOT)`, C (`gcc -O3`), C++ (`g++ -O3`), Rust (`rustc -O3`), and Go revealed eight primary bottlenecks in the NIR optimizer and native x86-64 backend:

1. **Missing branch-target barriers in NIR optimizer**: `lower.noqeri` lowers `while`/`if` control flow directly to `Jump`/`Branch` PCs without emitting `nqNirLabel()`. Basic-block CSE and `Load`/`Store` forwarding needed explicit `isTarget[pc]` marking.
2. **Overly conservative optimization barriers**: `BoundsCheck` (`nqNirHasSideEffect == true`) and local `Store` invalidated the entire basic-block CSE/constant epoch, preventing CSE across `i * 256 + j`, `PtrAdd`, and repeated `ConstI64` materializations.
3. **Expensive constant division & modulo (`idiv`)**: Every constant `Div`/`Mod` emitted `cqo; idiv rcx` (~30 cycles) instead of power-of-2 bit shifts/masks and Granlund–Montgomery signed multiply-shift sequences (~6 cycles).
4. **Redundant constant materialization & stack traffic**: Single-def `ConstI64` values were materialized to `rax` and spilled/reloaded via `[rbp - slot]` instead of being folded into `imm32` operands and on-demand `mov reg, imm`.
5. **Stack-spilled SSA temporaries & dead local stores**: Intra-block single-def SSA values spilled to `[rbp - slot]` on every instruction instead of using a caller-saved register pool (`r8..r11, rsi, rdi`) or passing directly in `rax`, and write-only local `Store`s emitted stack stores even after forwarding eliminated all `Load`s.
6. **Unfused `Cmp` + `Branch`**: Comparisons emitted 6 instructions (`cmp; setcc; movzx; mov [rbp-X]; test; je`) instead of fused `cmp; j<invCc>`.
7. **Constant locals occupying callee-saved registers**: Read-only constant locals (e.g., `let N: int = 256`) occupied one of the 5 callee-saved registers (`rbx, r12..r15`), forcing hot array pointers/accumulators onto the stack.
8. **Redundant `Load` moves before ALU/comparison**: Intra-block `Load`s from callee-saved variable registers emitted `mov` to `rax`/pool instead of aliasing directly (`regAliasHw`) when no intervening `Store` modifies the variable.

## Changes Implemented

- **`Compiler/selfhost/optimizer.noqeri`**:
  - Added jump/branch target discovery (`isTarget[131072]`) so basic-block CSE, constant deduplication, and `Load`/`Store` forwarding reset safely at every control-flow merge point.
  - Refined barrier handling so `BoundsCheck`, `OverflowCheck`, and `Store` do not wipe unrelated basic-block CSE/constant epochs.
  - Added 16-entry `Load`/`Store` forwarding, 16-entry `ConstI64` deduplication, and 32-entry CSE covering `nqNirPtrAdd()` and `nqNirBoundsCheck()`.
- **`Compiler/selfhost/native_x64.noqeri`**:
  - Added `nqX64MagicSignedDiv64` (signed 64-bit Granlund–Montgomery magic multiplier/shift computation) and power-of-2 signed `Div`/`Mod` strength reduction without `idiv`.
  - Added zero-emission single-def `ConstI64` on-demand materialization, single-store constant local folding (`varStoreCount == 1`), and dead local `Store` elision (`varLoads == 0 && !varHasAddr`).
  - Added caller-saved SSA register pool (`r8, r9, r10, r11, rsi, rdi`), `raxReg` pass-through (`regLastUsePc` consume-next-left), and safe intra-block `varReg` aliasing (`regAliasHw`) with x86-64 ModRM/SIB `rsp`/`r12` (`% 8 == 4`) and `rbp`/`r13` (`% 8 == 5`) encoding guards.
  - Added `Cmp` + `Branch` fusion (`cmp; j<invCc>`) and `imm32` / register-direct operands in `Add`/`Sub`/`Mul`/`Cmp`/`PtrAdd`/`StoreMemory`/`BoundsCheck`.
- **`Compiler/selfhost/trusted-stage2-native.{o,sha256}`**:
  - Updated Stage-2 native seed pin after Stage-4/5 bit-for-bit reproducible self-bootstrap (`3f9b5e56597245ab07d26678d85b06de92f39b7b51fec688613fa74ff36c5bbf`, `920,252` bytes vs `1,360,029` bytes baseline — **32.3% smaller compiler object**).

## Local Benchmark Results (`Intel(R) Xeon(R) CPU @ 2.30GHz x4`)

| Workload | Baseline Selfhost NIR | Optimized Selfhost NIR | Speedup | LLVM AOT | Go | JS (Node) | Python 3 |
|---|---:|---:|---:|---:|---:|---:|---:|
| `modulo_heavy` (100M) | 1.649s | **0.2759s** | **5.98x** | 0.0683s | 0.2831s | 0.8063s | 35.68s |
| `matrix_heavy` (512x512) | 1.778s | **0.4639s** | **3.83x** | 0.0741s | 0.1759s | 0.8056s | 37.19s |
| `sort_heavy` (8k) | 0.1974s | **0.0757s** | **2.61x** | 0.0126s | 0.0133s | 0.1251s | 5.639s |
| `image_heavy` (1024x1024) | 0.0659s | **0.01498s** | **4.40x** | 0.00806s | 0.01457s | 0.0897s | 0.927s |
| `bandwidth` (64 MiB) | 0.3027s (0.89 GB/s) | **0.1149s (2.34 GB/s)** | **2.63x** | 0.0717s | 0.0925s | 0.1999s | 5.782s |
| `boot` | 0.00195s | **0.001787s** | **1.09x** | 0.00018s | 0.00557s | 0.0670s | 0.0242s |

Selfhost NIR compile times are **0.0618s** (`bench_modulo`), **0.0674s** (`bench_matrix`), and **0.2164s** (`stress_200fn`), which is **2.1x–2.9x faster** than the C++ host LLVM backend (`0.1336s`, `0.1404s`, `0.6207s`).

## Verification

- `timeout 30 bash scripts/bootstrap-native.sh`: **PASS** (Stage 4/5 ELF64 `.o` & binary 100% bit-for-bit identical, validation exit 42).
- `./build-werror/noqeri doctor .`: **PASS** (`noqeri 0.1.6`, ABI v2).
- `ctest --test-dir build-werror -R '^(noqeri-(toolchain|optimizer-liveness|register-allocator-cfg|grammar-1-5|nqri-selftest|version|mcp-stdio|rev-|ai-rev))'`: **14/14 PASS**.
- `./tests/selfhost_rev_arm64_test.sh`: **PASS** (Stage-4 x86-64 REV ordering, Stage-4 AArch64 `qemu-aarch64`, Stage-4 bounds traps).
- `./scripts/verify_no_gc_symbols.sh build-selfhost-native/noqeri-stage4-native`: **PASS**.
- `python3 benchmarks/suite/rebuild_and_benchmark.py --skip-missing --suite all`: **PASS**.
- `python3 benchmarks/suite/bench_selfhost_vs_cpp.py`: **PASS**.
