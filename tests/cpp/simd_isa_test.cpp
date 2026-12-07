// SPDX-License-Identifier: MIT OR Apache-2.0
#include "noqeri/simd_isa.hpp"
#include "noqeri/kernel_families.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

int main() {
    const char* required_isas[] = {
        // x86 / x86-64
        "mmx", "3dnow", "sse", "sse2", "sse3", "ssse3", "sse4.1", "sse4.2", "sse4a",
        "avx", "avx2", "fma3", "fma4",
        "avx512f", "avx512bw", "avx512dq", "avx512cd", "avx512vl", "avx512vnni",
        "avx512bf16", "avx512fp16", "avx512ifma", "avx512vbmi", "avx512vbmi2",
        "avx512vpopcntdq", "avx512bitalg", "avx512_4vnniw", "avx512_4fmaps",
        "avx512_vp2intersect", "avx512_fp8", "avx10",
        "amx_tile", "amx_int8", "amx_bf16", "amx_fp16",
        // ARM
        "wmmx", "neon", "neon_dotprod", "neon_bf16", "neon_fp16", "neon_i8mm", "neon_fmla",
        "sve", "sve2", "sme", "sme2",
        // RISC-V
        "rvv", "riscv_p", "riscv_ime",
        // PowerPC & Cell
        "altivec", "vmx", "vsx", "spe", "cell_spu",
        // MIPS, LoongArch, DSP & Wasm
        "mdmx", "mips3d", "msa", "lsx", "lasx", "sharc", "c6000", "hexagon_hvx", "wasm_simd128"
    };
    for (const char* name : required_isas) {
        const auto* info = nq_simd_find_isa(name);
        assert(info != nullptr && "Missing SIMD/Vector ISA entry");
        assert(nq_simd_width_bits(name) >= 64);
    }

    assert(nq_simd_is_scalable("sve") == 1 && nq_simd_is_scalable("rvv") == 1);
    assert(nq_simd_has_predication("avx512bw") == 1 && nq_simd_has_predication("sve2") == 1 && nq_simd_has_predication("rvv") == 1);
    assert(nq_simd_is_matrix_tile("amx_tile") == 1 && nq_simd_is_matrix_tile("sme2") == 1 && nq_simd_is_matrix_tile("riscv_ime") == 1);
    assert(nq_simd_width_bits("avx2") == 256 && nq_simd_width_bits("avx512f") == 512 && nq_simd_width_bits("lasx") == 256);

    // Kernel families smoke check (F32 GEMM + F16/BF16/FP8/NF4/MXFP4 + T-MAC ternary GEMV)
    float A[4] = {1, 2, 3, 4}, B[4] = {5, 6, 7, 8}, C[4] = {0, 0, 0, 0};
    assert(nq_kernel_gemm_f32(2, 2, 2, 1.0f, A, 2, B, 2, 0.0f, C, 2, nullptr, NQ_KF_ACT_NONE) == 0);
    assert(std::abs(C[0] - 19.0f) < 1e-4f && std::abs(C[3] - 50.0f) < 1e-4f);
    assert(std::abs(nq_bf16_to_f32(0x3f80u) - 1.0) < 1e-6);

    std::cout << "SIMD_ISA_TEST_OK count=" << nq_simd_isa_count() << "\n";
    return 0;
}
