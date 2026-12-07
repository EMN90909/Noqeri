/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef NOQERI_KERNEL_FAMILIES_H
#define NOQERI_KERNEL_FAMILIES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ISA capability bitmask */
enum {
    NQ_KF_ISA_SSE42   = 1u << 0,
    NQ_KF_ISA_AVX2    = 1u << 1,
    NQ_KF_ISA_AVX512F = 1u << 2,
    NQ_KF_ISA_FMA     = 1u << 3,
    NQ_KF_ISA_F16C    = 1u << 4,
    NQ_KF_ISA_NEON    = 1u << 5,
    NQ_KF_ISA_SVE     = 1u << 6
};

/* Kernel backend selection */
enum {
    NQ_KF_BACKEND_REF         = 0,
    NQ_KF_BACKEND_SIMD_TILED  = 1,
    NQ_KF_BACKEND_VENDOR_BLAS = 2,
    NQ_KF_BACKEND_Q_BLOCK     = 3,
    NQ_KF_BACKEND_LUT_TMAC    = 4
};

/* Activation fusion */
enum {
    NQ_KF_ACT_NONE = 0,
    NQ_KF_ACT_RELU = 1,
    NQ_KF_ACT_SILU = 2,
    NQ_KF_ACT_GELU = 3
};

/* Vendor BLAS hook signature (OpenBLAS / MKL / Accelerate / oneDNN / KleidiAI) */
typedef int (*nq_vendor_gemm_f32_fn)(size_t M, size_t N, size_t K,
                                     float alpha, const float *A, size_t lda,
                                     const float *B, size_t ldb,
                                     float beta, float *C, size_t ldc);

uint64_t nq_kernel_detect_isa(void);
void nq_kernel_register_blas_f32(nq_vendor_gemm_f32_fn fn);
int64_t nq_kernel_select_backend(int64_t requested);

/* Cache-aligned memory & monotonic nanosecond timer */
void *nq_kf_aligned_alloc(size_t alignment, size_t bytes);
void nq_kf_aligned_free(void *ptr);
uint64_t nq_kf_now_ns(void);

/* 1. Cache-blocked (64x64x64) F32 GEMM with restrict non-aliasing + fused bias/activation */
int64_t nq_kernel_gemm_f32(size_t M, size_t N, size_t K,
                           float alpha, const float *A, size_t lda,
                           const float *B, size_t ldb,
                           float beta, float *C, size_t ldc,
                           const float *bias, int32_t activation);

/* 2. Low-bit dequantization primitives (F16, BF16, FP8 E4M3, NF4, MXFP4) */
double nq_f16_to_f32(uint16_t bits);
double nq_bf16_to_f32(uint16_t bits);
double nq_fp8_e4m3_to_f32(uint8_t bits);
double nq_nf4_to_f32(uint8_t nibble, double scale);
double nq_mxfp4_to_f32(uint8_t nibble, uint8_t e8m0_exp);

/* Fused INT8 / INT4 GEMV: unpacks in registers and accumulates in F32/F64 */
int64_t nq_gemv_int8_f32(size_t M, size_t K, const int8_t *W, const float *scales, const float *x, float *y);
int64_t nq_gemv_int4_f32(size_t M, size_t K, const uint8_t *W_packed, const float *scales, const float *x, float *y);

/* 3. GGML-style block-scaled & ternary dot products (Q8_0, Q4_0, TQ1_0) */
double nq_vec_dot_q8_0(size_t n_blocks, const float *a_scales, const int8_t *a_qs,
                       const float *b_scales, const int8_t *b_qs);
double nq_vec_dot_q4_0(size_t n_blocks, const float *w_scales, const uint8_t *w_qs, const float *x);
double nq_vec_dot_tq1_0(size_t n_blocks, const float *w_scales, const uint8_t *w_trits, const float *x);

/* 4. Lookup-table & weight-regrouped kernels (T-MAC / TL1 / I2_S style) */
void nq_lut_build_4x2bit(const float *x4, float *lut16);
int64_t nq_lut_ternary_gemv(size_t M, size_t K, const uint8_t *W_2bit_packed,
                            const float *scales, const float *x, float *y);

#ifdef __cplusplus
}
#endif

#endif /* NOQERI_KERNEL_FAMILIES_H */
