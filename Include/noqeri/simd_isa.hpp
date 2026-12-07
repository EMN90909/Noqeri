/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef NOQERI_SIMD_ISA_HPP
#define NOQERI_SIMD_ISA_HPP

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NqSimdArch {
    NQ_ARCH_X86 = 1,
    NQ_ARCH_ARM = 2,
    NQ_ARCH_RISCV = 3,
    NQ_ARCH_PPC = 4,
    NQ_ARCH_MIPS = 5,
    NQ_ARCH_LOONGARCH = 6,
    NQ_ARCH_DSP_WASM = 7
} NqSimdArch;

typedef struct NqSimdIsaInfo {
    const char *name;
    const char *family;
    NqSimdArch arch;
    uint32_t width_bits;
    uint32_t reg_count;
    uint8_t scalable;
    uint8_t predicated;
    uint8_t matrix_tile;
    uint8_t legacy;
    const char *compiler_flag;
} NqSimdIsaInfo;

size_t nq_simd_isa_count(void);
const NqSimdIsaInfo *nq_simd_isa_at(size_t index);
const NqSimdIsaInfo *nq_simd_find_isa(const char *name);
int nq_cpu_has_feature(const char *name);
uint32_t nq_simd_width_bits(const char *name);
uint32_t nq_simd_is_scalable(const char *name);
uint32_t nq_simd_has_predication(const char *name);
uint32_t nq_simd_is_matrix_tile(const char *name);
const char *nq_simd_target_flag(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* NOQERI_SIMD_ISA_HPP */
