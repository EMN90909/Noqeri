# Noqeri Version Benchmark History (`v0.1.5.1` – `v0.1.5.5`)

## GitHub Actions comparison

The repository also runs a reproducible benchmark gate on GitHub Actions using
the `ubuntu-24.04` runner and the checked-in five-run median harness. The gate
compares Noqeri LLVM AOT and C-compat output with C, C++, Rust, Zig, Go, Nim,
Node.js and Python workloads. Results from the latest successful run are stored
as the `llvm-thinlto-median-gate` workflow artifact and must be copied into a
dated report before making cross-runner performance claims. Hosted-runner
results are directional: GitHub may change CPU models and scheduling, so they
must not be compared numerically with the historical Intel Xeon local table
below without recording the runner image, toolchain versions and commit SHA.

The production health summary is therefore split into two signals:

- **Correctness health:** all required compiler and runtime checks pass.
- **Performance health:** no workload exceeds its recorded runner-specific
  regression threshold, with checksums matching the expected outputs.

Native self-hosting is intentionally not part of the production compiler claim
or this performance gate.

All versions were built from their respective release commits in Release mode and benchmarked on the same host (`Intel Xeon @ 2.30 GHz`, 2 vCPUs, AVX2/FMA) using [`harness_rss.c`](../suite/harness_rss.c) (`vfork`+`wait4` kernel `ru_maxrss`).

## Cross-Version Comparison (LLVM AOT & C Compat / Direct Native)

| Version | Backend | Modulo (10M) | Matrix (256x256) | Sorting (2k) | Image (512x512) | Peak Exec RAM | Compile Time (Range) | Peak Compile RAM | Report |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| **v0.1.5.1** | LLVM AOT | 0.006647 s | 0.007409 s | 0.000728 s | 0.001571 s | 512 KB – 2.50 MB | 0.319–0.340 s | 58.88 MB–60.00 MB | [v0.1.5.1.md](v0.1.5.1.md) |
| **v0.1.5.1** | Direct Native | 0.003745 s | 0.009179 s | 0.000929 s | 0.001295 s | 512 KB – 2.50 MB | 0.099–0.113 s | 17.50 MB–17.50 MB | [v0.1.5.1.md](v0.1.5.1.md) |
| **v0.1.5.1** | C Compat | 0.009187 s | 0.008246 s | 0.001005 s | 0.001938 s | 512 KB – 2.50 MB | 0.175–0.206 s | 19.00 MB–20.75 MB | [v0.1.5.1.md](v0.1.5.1.md) |
| **v0.1.5.2** | LLVM AOT | 0.008487 s | 0.009645 s | 0.002451 s | 0.003434 s | 512 KB – 2.50 MB | 0.229–0.242 s | 58.62 MB–60.00 MB | [v0.1.5.2.md](v0.1.5.2.md) |
| **v0.1.5.2** | C Compat | 0.009255 s | 0.014785 s | 0.000440 s | 0.001762 s | 512 KB – 2.50 MB | 0.172–0.204 s | 18.62 MB–20.62 MB | [v0.1.5.2.md](v0.1.5.2.md) |
| **v0.1.5.3** | LLVM AOT | 0.006644 s | 0.007231 s | 0.000600 s | 0.001436 s | 512 KB – 2.50 MB | 0.335–0.353 s | 59.38 MB–60.75 MB | [v0.1.5.3.md](v0.1.5.3.md) |
| **v0.1.5.3** | C Compat | 0.009175 s | 0.017992 s | 0.000456 s | 0.001880 s | 512 KB – 2.50 MB | 0.184–0.227 s | 20.00 MB–22.00 MB | [v0.1.5.3.md](v0.1.5.3.md) |
| **v0.1.5.4** | LLVM AOT | 0.006609 s | 0.007459 s | 0.000597 s | 0.001394 s | 512 KB – 2.50 MB | 0.337–0.355 s | 59.38 MB–60.75 MB | [v0.1.5.4.md](v0.1.5.4.md) |
| **v0.1.5.4** | C Compat | 0.009212 s | 0.014146 s | 0.000442 s | 0.001806 s | 512 KB – 2.50 MB | 0.187–0.220 s | 19.88 MB–21.88 MB | [v0.1.5.4.md](v0.1.5.4.md) |
| **v0.1.5.5** | LLVM AOT | 0.006517 s | 0.008078 s | 0.000578 s | 0.001445 s | 512 KB – 2.50 MB | 0.224–0.244 s | 58.62 MB–60.00 MB | [v0.1.5.5.md](v0.1.5.5.md) |
| **v0.1.5.5** | C Compat | 0.009349 s | 0.014819 s | 0.000422 s | 0.001828 s | 512 KB – 2.50 MB | 0.179–0.210 s | 18.50 MB–20.50 MB | [v0.1.5.5.md](v0.1.5.5.md) |

## Supported SIMD / Vector ISA Profiles (`0.1.5.5+`)

| Extension / ISA | Architecture | Vector Width | `--isa` Flag | Best For & Device Reality |
| --- | --- | --- | --- | --- |
| **SSE2 / SSE4.2** | x86-64 | 128-bit (XMM) | `sse2` / `sse4.2` | Universal baseline on every 64-bit x86 CPU (including older laptops/Celerons); SSE4.2 adds string/CRC helpers. |
| **AVX2 + FMA** | x86-64 | 256-bit (YMM) | `avx2` / `avx2+fma` | Sweet spot on modern x86 CPUs (Intel Haswell+ / AMD Excavator+); FMA fuses multiply-add into one rounding step. |
| **AVX-512 / AVX10** | x86-64 | 512-bit (ZMM) | `avx512` / `avx10` | Wide vectors + per-lane mask registers (`k0`–`k7`); great on modern servers/select cores, not on all consumer/older chips. |
| **ARM NEON** | ARM64 (AArch64) | 128-bit (Q regs) | `neon` | Standard SIMD on Android phones, Raspberry Pi/ARM SBCs, and Apple Silicon. |
| **ARM SVE / SVE2** | ARM64 | 128–2048-bit (scalable) | `sve` / `sve2` | Vector-length agnostic or fixed-width SIMD on newer ARM cores. |
| **RISC-V RVV** | RISC-V | Scalable vector length | `rvv` | Vector extensions for RISC-V hardware. |
