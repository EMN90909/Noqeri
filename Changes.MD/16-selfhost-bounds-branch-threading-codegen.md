# 16 — Self-Hosted Proven Loop Bounds-Check Elimination, Branch Threading & Codegen Optimizations

Date: 2026-12-24
Scope: `Compiler/selfhost/optimizer.noqeri`, `Compiler/selfhost/native_x64.noqeri`, `Compiler/selfhost/trusted-stage2-native.{o,sha256}`

## Changes Implemented

1. **Sound Loop-Induction Interval & `BoundsCheck` Elimination (`Compiler/selfhost/optimizer.noqeri`)**:
   - Added `nqOptimizerEliminateProvenBoundsChecksWithScratch` (reusing `nqOptimizerRun`'s scratch arrays with zero extra stack allocation).
   - Scans natural single-entry backward-jump loops outer-to-inner so outer loop bounds (e.g. `i < 256`, `j < 2000`) propagate into inner initializations (`k = j - 1`).
   - Handles both `Lt`/`Le` positive-step loops (`while i < N`, `while j < N`, `while k < N`) and `Ge` negative-step loops with `&&` short-circuit `condSym` headers (`while k >= 0 && arr[k] > key`).
   - Tracks overflow-guarded `[lo, hi]` intervals across `ConstI64`, `Load`, `Move`, `Cast`, `Add`, `Sub`, and `Mul`, eliminating all proven-safe `BoundsCheck`s in `bench_matrix`, `bench_sort` inner loop, `bench_image`, and `bench_bandwidth` while preserving runtime out-of-bounds traps (`selfhost_rev_arm64_test.sh` verified).

2. **Short-Circuit Branch Threading (`Compiler/selfhost/optimizer.noqeri`)**:
   - Added `nqOptimizerThreadBranches` to thread `Branch(cond, joinPc)` directly to `exitPc` when `cond == 0` implies `joinSym == 0` and `joinPc` executes `Load(joinSym); Branch(..., exitPc)`.
   - Eliminates `joinPc` merge barriers in `&&`/`||` conditions, allowing `Load`/`Store` forwarding and `Cmp + Branch` fusion to emit `cmp; jl` and `cmp; jle` directly.

3. **x86-64 Codegen Enhancements (`Compiler/selfhost/native_x64.noqeri`)**:
   - **Loop-depth-weighted variable allocation**: Weighted variable uses (`1 / 16 / 256 / 4096` by loop nesting depth via `loopDepthDelta`) and allocated up to 5 callee-saved registers (`rbx, r12..r15`, prioritizing call-spanning locals) plus up to 2 caller-saved registers (`rsi, rdi`) for call-free locals (`varFirstPc > lastClobberPc && lastClobberPc < firstJumpTargetPc`).
   - **In-place `varReg` `Add`/`Sub` fusion**: Fused `v = v + rhs` and `v = v - rhs` into single `add reg, imm32/reg` and `sub reg, imm32/reg` instructions.
   - **Direct register addressing & commutative operand swapping**:
     - `PtrAdd`: uses `baseHw` directly in `nqX64EmitLeaSibRax` (`baseHw % 8 != 4 && baseHw % 8 != 5`).
     - `StoreMemory`: uses `addrHw` directly (`mov [addrHw], valHw/rax`) and preserves `rax` via `rcx` fallback when `addrHw < 0 && raxReg == ins.right`.
     - `Add`/`Mul`: swaps commutative integer operands when `raxReg == ins.right && raxReg != ins.left`, and extends Pass 1.6 consume-next-left to `right == d` for integer `Add`, `Mul`, and `StoreMemory`.
     - `fusedBranch`: skips dead zero-emission `Store`s (`varLoads == 0 && !varHasAddr`).

4. **Stage-2 Native Pin (`Compiler/selfhost/trusted-stage2-native.{o,sha256}`)**:
   - Promoted verified Stage-4/5 bit-for-bit identical object (`944,627` bytes, SHA-256 `6a21b032f9c6e47203cecc92c5483c74b38a58eb5ba1c549491300b0e4be1e7f`).

## Local Benchmark Results (`Intel(R) Xeon(R) CPU @ 2.30GHz x4`)

| Workload | Baseline (`b6178f2`) | Previous (`f47c173`) | Current | Total Speedup vs Baseline | LLVM AOT | Go | Node.js |
|---|---:|---:|---:|---:|---:|---:|---:|
| `modulo_heavy` (100M) | 1.649s | 0.2759s | **0.2477s** | **6.66x** | 0.0710s | 0.2954s | 0.8187s |
| `matrix_heavy` (512x512) | 1.778s | 0.4639s | **0.3350s** | **5.31x** | 0.0762s | 0.1863s | 0.8157s |
| `sort_heavy` (8k) | 0.1974s | 0.0757s | **0.03906s** | **5.05x** | 0.01279s | 0.01326s | 0.1277s |
| `image_heavy` (1024x1024) | 0.0659s | 0.01498s | **0.01556s** | **4.24x** | 0.00817s | 0.02186s | 0.0930s |
| `bandwidth` (64 MiB) | 0.3027s (0.89 GB/s) | 0.1149s (2.34 GB/s) | **0.0947s (2.83 GB/s)** | **3.20x** | 0.0717s | 0.0912s | 0.2036s |
| `boot` | 0.00195s | 0.001787s | **0.001865s** | **1.05x** | 0.00014s | 0.00203s | 0.0654s |

Selfhost NIR compile times (`bench_selfhost_vs_cpp.py`): `0.0652s` (`bench_modulo`), `0.0670s` (`bench_matrix`), `0.2059s` (`stress_200fn`) — **1.8x–2.9x faster** than the C++ host LLVM backend.

## Verification

- `timeout 45 bash scripts/bootstrap-native.sh`: **PASS** (Stage 4/5 bit-for-bit identical, validation exit 42).
- `./build-werror/noqeri doctor .`: **PASS**.
- `ctest --test-dir build-werror -R '^(noqeri-(toolchain|optimizer-liveness|register-allocator-cfg|grammar-1-5|nqri-selftest|version|mcp-stdio|rev-|ai-rev))'`: **14/14 PASS**.
- `./tests/selfhost_rev_arm64_test.sh`: **PASS**.
- `./scripts/verify_no_gc_symbols.sh build-selfhost-native/noqeri-stage4-native`: **PASS**.
