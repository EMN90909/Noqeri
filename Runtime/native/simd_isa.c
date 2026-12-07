/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#include "noqeri/simd_isa.hpp"

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#include <cpuid.h>
#endif

static const NqSimdIsaInfo kSimdIsas[] = {
    /* x86 / x86-64 */
    {"mmx", "x86-mmx", NQ_ARCH_X86, 64, 8, 0, 0, 0, 1, "-mmmx"},
    {"3dnow", "x86-3dnow", NQ_ARCH_X86, 64, 8, 0, 0, 0, 1, "-m3dnow"},
    {"sse", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse"},
    {"sse2", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse2"},
    {"sse3", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse3"},
    {"ssse3", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-mssse3"},
    {"sse4.1", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse4.1"},
    {"sse4.2", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse4.2"},
    {"sse4a", "x86-sse", NQ_ARCH_X86, 128, 16, 0, 0, 0, 0, "-msse4a"},
    {"avx", "x86-avx", NQ_ARCH_X86, 256, 16, 0, 0, 0, 0, "-mavx"},
    {"avx2", "x86-avx", NQ_ARCH_X86, 256, 16, 0, 0, 0, 0, "-mavx2"},
    {"fma3", "x86-fma", NQ_ARCH_X86, 256, 16, 0, 0, 0, 0, "-mfma"},
    {"fma4", "x86-fma", NQ_ARCH_X86, 256, 16, 0, 0, 0, 0, "-mfma4"},
    {"avx512f", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512f"},
    {"avx512bw", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512bw"},
    {"avx512dq", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512dq"},
    {"avx512cd", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512cd"},
    {"avx512vl", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vl"},
    {"avx512vnni", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vnni"},
    {"avx512bf16", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512bf16"},
    {"avx512fp16", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512fp16"},
    {"avx512ifma", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512ifma"},
    {"avx512vbmi", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vbmi"},
    {"avx512vbmi2", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vbmi2"},
    {"avx512vpopcntdq", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vpopcntdq"},
    {"avx512bitalg", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512bitalg"},
    {"avx512_4vnniw", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx5124vnniw"},
    {"avx512_4fmaps", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx5124fmaps"},
    {"avx512_vp2intersect", "x86-avx512", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx512vp2intersect"},
    {"avx512_fp8", "x86-avx10", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx10.1"},
    {"avx10", "x86-avx10", NQ_ARCH_X86, 512, 32, 0, 1, 0, 0, "-mavx10.1"},
    {"amx_tile", "x86-amx", NQ_ARCH_X86, 8192, 8, 0, 0, 1, 0, "-mamx-tile"},
    {"amx_int8", "x86-amx", NQ_ARCH_X86, 8192, 8, 0, 0, 1, 0, "-mamx-int8"},
    {"amx_bf16", "x86-amx", NQ_ARCH_X86, 8192, 8, 0, 0, 1, 0, "-mamx-bf16"},
    {"amx_fp16", "x86-amx", NQ_ARCH_X86, 8192, 8, 0, 0, 1, 0, "-mamx-fp16"},
    /* ARM (AArch32 / AArch64) */
    {"wmmx", "arm-wmmx", NQ_ARCH_ARM, 64, 16, 0, 0, 0, 1, "-mcpu=iwmmxt"},
    {"neon", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-mfpu=neon"},
    {"neon_dotprod", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-march=armv8.2-a+dotprod"},
    {"neon_bf16", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-march=armv8.6-a+bf16"},
    {"neon_fp16", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-march=armv8.2-a+fp16"},
    {"neon_i8mm", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-march=armv8.2-a+i8mm"},
    {"neon_fmla", "arm-neon", NQ_ARCH_ARM, 128, 32, 0, 0, 0, 0, "-march=armv8.2-a+fp16fml"},
    {"sve", "arm-sve", NQ_ARCH_ARM, 2048, 32, 1, 1, 0, 0, "-march=armv8.2-a+sve"},
    {"sve2", "arm-sve", NQ_ARCH_ARM, 2048, 32, 1, 1, 0, 0, "-march=armv9-a+sve2"},
    {"sme", "arm-sme", NQ_ARCH_ARM, 2048, 32, 1, 1, 1, 0, "-march=armv9-a+sme"},
    {"sme2", "arm-sme", NQ_ARCH_ARM, 2048, 32, 1, 1, 1, 0, "-march=armv9.2-a+sme2"},
    /* RISC-V */
    {"rvv", "riscv-rvv", NQ_ARCH_RISCV, 1024, 32, 1, 1, 0, 0, "-march=rv64gcv"},
    {"riscv_p", "riscv-p", NQ_ARCH_RISCV, 64, 32, 0, 0, 0, 0, "-march=rv64gcp"},
    {"riscv_ime", "riscv-ime", NQ_ARCH_RISCV, 1024, 32, 1, 1, 1, 0, "-march=rv64gcv_xthead"},
    /* PowerPC / IBM POWER & Cell */
    {"altivec", "ppc-vmx", NQ_ARCH_PPC, 128, 32, 0, 0, 0, 0, "-maltivec"},
    {"vmx", "ppc-vmx", NQ_ARCH_PPC, 128, 32, 0, 0, 0, 0, "-maltivec"},
    {"vsx", "ppc-vsx", NQ_ARCH_PPC, 128, 64, 0, 0, 0, 0, "-mvsx"},
    {"spe", "ppc-spe", NQ_ARCH_PPC, 64, 32, 0, 0, 0, 1, "-mspe"},
    {"cell_spu", "cell-spu", NQ_ARCH_PPC, 128, 128, 0, 0, 0, 1, "-mabi=spe"},
    /* MIPS & LoongArch & DSP/Wasm */
    {"mdmx", "mips-mdmx", NQ_ARCH_MIPS, 64, 32, 0, 0, 0, 1, "-mdmx"},
    {"mips3d", "mips-3d", NQ_ARCH_MIPS, 64, 32, 0, 0, 0, 1, "-mmips3d"},
    {"msa", "mips-msa", NQ_ARCH_MIPS, 128, 32, 0, 0, 0, 0, "-mmsa"},
    {"lsx", "loongarch-lsx", NQ_ARCH_LOONGARCH, 128, 32, 0, 0, 0, 0, "-mlsx"},
    {"lasx", "loongarch-lasx", NQ_ARCH_LOONGARCH, 256, 32, 0, 0, 0, 0, "-mlasx"},
    {"sharc", "dsp-sharc", NQ_ARCH_DSP_WASM, 64, 16, 0, 0, 0, 0, ""},
    {"c6000", "dsp-c6000", NQ_ARCH_DSP_WASM, 64, 32, 0, 0, 0, 0, ""},
    {"hexagon_hvx", "dsp-hvx", NQ_ARCH_DSP_WASM, 1024, 32, 0, 1, 0, 0, "-mhvx"},
    {"wasm_simd128", "wasm-simd", NQ_ARCH_DSP_WASM, 128, 16, 0, 0, 0, 0, "-msimd128"},
};

static char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static int eq_nocase(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = ascii_lower(*a++);
        char cb = ascii_lower(*b++);
        if (ca == '-') ca = '_';
        if (cb == '-') cb = '_';
        if (ca != cb) return 0;
    }
    return *a == '\0' && *b == '\0';
}

size_t nq_simd_isa_count(void) {
    return sizeof(kSimdIsas) / sizeof(kSimdIsas[0]);
}

const NqSimdIsaInfo *nq_simd_isa_at(size_t index) {
    if (index >= nq_simd_isa_count()) return NULL;
    return &kSimdIsas[index];
}

const NqSimdIsaInfo *nq_simd_find_isa(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; i < nq_simd_isa_count(); ++i) {
        if (eq_nocase(kSimdIsas[i].name, name)) return &kSimdIsas[i];
    }
    return NULL;
}

int nq_cpu_has_feature(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    if (!info) return 0;
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
    if (info->arch != NQ_ARCH_X86) return 0;
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (!__get_cpuid(1, &a, &b, &c, &d)) return 0;
    if (eq_nocase(info->name, "mmx")) return (d & (1u << 23)) != 0;
    if (eq_nocase(info->name, "sse")) return (d & (1u << 25)) != 0;
    if (eq_nocase(info->name, "sse2")) return (d & (1u << 26)) != 0;
    if (eq_nocase(info->name, "sse3")) return (c & (1u << 0)) != 0;
    if (eq_nocase(info->name, "ssse3")) return (c & (1u << 9)) != 0;
    if (eq_nocase(info->name, "sse4.1")) return (c & (1u << 19)) != 0;
    if (eq_nocase(info->name, "sse4.2")) return (c & (1u << 20)) != 0;
    int osx = (c & (1u << 27)) != 0;
    unsigned x = 0, y = 0;
    if (osx) __asm__ volatile("xgetbv" : "=a"(x), "=d"(y) : "c"(0));
    uint64_t xcr0 = ((uint64_t)y << 32) | x;
    int avx_os = osx && ((xcr0 & 6u) == 6u);
    if (eq_nocase(info->name, "avx")) return avx_os && ((c & (1u << 28)) != 0);
    if (eq_nocase(info->name, "fma3")) return avx_os && ((c & (1u << 12)) != 0);
    if (!__get_cpuid_count(7, 0, &a, &b, &c, &d)) return 0;
    if (eq_nocase(info->name, "avx2")) return avx_os && ((b & (1u << 5)) != 0);
    int avx512_os = avx_os && ((xcr0 & 0xe6u) == 0xe6u);
    if (eq_nocase(info->name, "avx512f")) return avx512_os && ((b & (1u << 16)) != 0);
    if (eq_nocase(info->name, "avx512bw")) return avx512_os && ((b & (1u << 30)) != 0);
    if (eq_nocase(info->name, "avx512dq")) return avx512_os && ((b & (1u << 17)) != 0);
    if (eq_nocase(info->name, "avx512vl")) return avx512_os && ((b & (1u << 31)) != 0);
    if (eq_nocase(info->name, "avx512vnni")) return avx512_os && ((c & (1u << 11)) != 0);
    if (eq_nocase(info->name, "amx_tile")) return (d & (1u << 24)) != 0;
    if (eq_nocase(info->name, "amx_int8")) return (d & (1u << 25)) != 0;
    if (eq_nocase(info->name, "amx_bf16")) return (d & (1u << 22)) != 0;
    return 0;
#elif defined(__aarch64__)
    if (eq_nocase(info->name, "neon")) return 1;
    return 0;
#elif defined(__wasm_simd128__)
    if (eq_nocase(info->name, "wasm_simd128")) return 1;
    return 0;
#else
    return 0;
#endif
}

uint32_t nq_simd_width_bits(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    return info ? info->width_bits : 0;
}

uint32_t nq_simd_is_scalable(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    return info ? info->scalable : 0;
}

uint32_t nq_simd_has_predication(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    return info ? info->predicated : 0;
}

uint32_t nq_simd_is_matrix_tile(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    return info ? info->matrix_tile : 0;
}

const char *nq_simd_target_flag(const char *name) {
    const NqSimdIsaInfo *info = nq_simd_find_isa(name);
    return info ? info->compiler_flag : "";
}
