/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "noqeri/kernel_families.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#endif

static nq_vendor_gemm_f32_fn g_vendor_blas_f32 = NULL;

uint64_t nq_kernel_detect_isa(void) {
    uint64_t mask = 0;
#if defined(__x86_64__) || defined(_M_X64)
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (__get_cpuid(1, &a, &b, &c, &d)) {
        if (c & (1u << 20)) mask |= NQ_KF_ISA_SSE42;
        int osx = (c & (1u << 27)) != 0;
        int avx = osx && ((c & (1u << 28)) != 0);
        unsigned x = 0, y = 0;
        if (osx) {
            __asm__ volatile("xgetbv" : "=a"(x), "=d"(y) : "c"(0));
            avx = avx && ((((uint64_t)y << 32) | x) & 6u) == 6u;
        }
        if (avx && (c & (1u << 12))) mask |= NQ_KF_ISA_FMA;
        if (avx && (c & (1u << 29))) mask |= NQ_KF_ISA_F16C;
        if (avx && __get_cpuid_count(7, 0, &a, &b, &c, &d)) {
            if (b & (1u << 5)) mask |= NQ_KF_ISA_AVX2;
            if ((b & (1u << 16)) && ((((uint64_t)y << 32) | x) & 0xe6u) == 0xe6u)
                mask |= NQ_KF_ISA_AVX512F;
        }
    }
#elif defined(__aarch64__)
    mask |= NQ_KF_ISA_NEON;
#endif
    return mask;
}

void nq_kernel_register_blas_f32(nq_vendor_gemm_f32_fn fn) {
    g_vendor_blas_f32 = fn;
}

int64_t nq_kernel_select_backend(int64_t requested) {
    if (requested == NQ_KF_BACKEND_VENDOR_BLAS && g_vendor_blas_f32 != NULL)
        return NQ_KF_BACKEND_VENDOR_BLAS;
    if (requested == NQ_KF_BACKEND_LUT_TMAC || requested == NQ_KF_BACKEND_Q_BLOCK || requested == NQ_KF_BACKEND_REF)
        return requested;
    if (nq_kernel_detect_isa() & (NQ_KF_ISA_AVX2 | NQ_KF_ISA_AVX512F | NQ_KF_ISA_NEON))
        return NQ_KF_BACKEND_SIMD_TILED;
    return NQ_KF_BACKEND_REF;
}

void *nq_kf_aligned_alloc(size_t alignment, size_t bytes) {
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    void *ptr = NULL;
    if (posix_memalign(&ptr, alignment, bytes ? bytes : alignment) != 0) return NULL;
    return ptr;
}

void nq_kf_aligned_free(void *ptr) {
    free(ptr);
}

uint64_t nq_kf_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static inline float apply_act_f32(float v, int32_t act) {
    if (act == NQ_KF_ACT_RELU) return v > 0.0f ? v : 0.0f;
    if (act == NQ_KF_ACT_SILU) return v / (1.0f + expf(-v));
    if (act == NQ_KF_ACT_GELU) return 0.5f * v * (1.0f + tanhf(0.7978845608f * (v + 0.044715f * v * v * v)));
    return v;
}

int64_t nq_kernel_gemm_f32(size_t M, size_t N, size_t K,
                           float alpha, const float * __restrict__ A, size_t lda,
                           const float * __restrict__ B, size_t ldb,
                           float beta, float * __restrict__ C, size_t ldc,
                           const float * __restrict__ bias, int32_t activation) {
    if (!A || !B || !C || lda < K || ldb < N || ldc < N) return -1;
    if (g_vendor_blas_f32 && !bias && activation == NQ_KF_ACT_NONE) {
        return g_vendor_blas_f32(M, N, K, alpha, A, lda, B, ldb, beta, C, ldc);
    }

    /* Scale C by beta first */
    for (size_t i = 0; i < M; ++i) {
        float * __restrict__ crow = C + i * ldc;
        if (beta == 0.0f) {
            memset(crow, 0, N * sizeof(float));
        } else if (beta != 1.0f) {
            for (size_t j = 0; j < N; ++j) crow[j] *= beta;
        }
    }

    /* 64x64x64 cache-blocked tiled GEMM */
    const size_t BM = 64, BN = 64, BK = 64;
    for (size_t ii = 0; ii < M; ii += BM) {
        size_t i_end = (ii + BM < M) ? ii + BM : M;
        for (size_t kk = 0; kk < K; kk += BK) {
            size_t k_end = (kk + BK < K) ? kk + BK : K;
            for (size_t jj = 0; jj < N; jj += BN) {
                size_t j_end = (jj + BN < N) ? jj + BN : N;
                for (size_t i = ii; i < i_end; ++i) {
                    const float * __restrict__ arow = A + i * lda;
                    float * __restrict__ crow = C + i * ldc;
                    for (size_t k = kk; k < k_end; ++k) {
                        float aik = alpha * arow[k];
                        const float * __restrict__ brow = B + k * ldb;
                        for (size_t j = jj; j < j_end; ++j) {
                            crow[j] += aik * brow[j];
                        }
                    }
                }
            }
        }
    }

    if (bias || activation != NQ_KF_ACT_NONE) {
        for (size_t i = 0; i < M; ++i) {
            float * __restrict__ crow = C + i * ldc;
            for (size_t j = 0; j < N; ++j) {
                float v = crow[j] + (bias ? bias[j] : 0.0f);
                crow[j] = apply_act_f32(v, activation);
            }
        }
    }
    return 0;
}

/* 2. Low-bit dequantization primitives */
double nq_f16_to_f32(uint16_t h) {
    uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
    uint32_t exp  = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x03FFu;
    uint32_t fbits = 0;
    if (exp == 0) {
        if (mant == 0) fbits = sign;
        else {
            exp = 1;
            while ((mant & 0x0400u) == 0) { mant <<= 1; exp--; }
            mant &= 0x03FFu;
            fbits = sign | ((exp + 112u) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        fbits = sign | 0x7F800000u | (mant << 13);
    } else {
        fbits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float out;
    memcpy(&out, &fbits, sizeof(out));
    return (double)out;
}

double nq_bf16_to_f32(uint16_t b) {
    uint32_t fbits = ((uint32_t)b) << 16;
    float out;
    memcpy(&out, &fbits, sizeof(out));
    return (double)out;
}

double nq_fp8_e4m3_to_f32(uint8_t bits) {
    uint32_t sign = (bits >> 7) & 1u;
    uint32_t exp  = (bits >> 3) & 0x0Fu;
    uint32_t mant = bits & 0x07u;
    double val;
    if (exp == 0) val = ldexp((double)mant / 8.0, -6);
    else if (exp == 15 && mant == 7) return NAN;
    else val = ldexp(1.0 + (double)mant / 8.0, (int)exp - 7);
    return sign ? -val : val;
}

static const float NF4_TABLE[16] = {
    -1.0f, -0.6961928f, -0.52507305f, -0.3949175f,
    -0.28444138f, -0.18477343f, -0.09105004f, 0.0f,
    0.0795803f, 0.1609302f, 0.2461123f, 0.33791524f,
    0.44070983f, 0.562617f, 0.72295684f, 1.0f
};

double nq_nf4_to_f32(uint8_t nibble, double scale) {
    return (double)NF4_TABLE[nibble & 0x0Fu] * scale;
}

static const float MXFP4_E2M1[8] = { 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f };

double nq_mxfp4_to_f32(uint8_t nibble, uint8_t e8m0_exp) {
    float mag = MXFP4_E2M1[nibble & 0x07u];
    float signed_val = (nibble & 0x08u) ? -mag : mag;
    double scale = ldexp(1.0, (int)e8m0_exp - 127);
    return (double)signed_val * scale;
}

int64_t nq_gemv_int8_f32(size_t M, size_t K, const int8_t * __restrict__ W,
                         const float * __restrict__ scales, const float * __restrict__ x, float * __restrict__ y) {
    if (!W || !scales || !x || !y) return -1;
    for (size_t i = 0; i < M; ++i) {
        const int8_t * __restrict__ wrow = W + i * K;
        float acc = 0.0f;
        for (size_t k = 0; k < K; ++k) acc += (float)wrow[k] * x[k];
        y[i] = acc * scales[i];
    }
    return 0;
}

int64_t nq_gemv_int4_f32(size_t M, size_t K, const uint8_t * __restrict__ W_packed,
                         const float * __restrict__ scales, const float * __restrict__ x, float * __restrict__ y) {
    if (!W_packed || !scales || !x || !y || (K % 2) != 0) return -1;
    size_t halfK = K / 2;
    for (size_t i = 0; i < M; ++i) {
        const uint8_t * __restrict__ wrow = W_packed + i * halfK;
        float acc = 0.0f;
        for (size_t k = 0; k < halfK; ++k) {
            uint8_t byte = wrow[k];
            int lo = (int)(byte & 0x0Fu) - 8;
            int hi = (int)(byte >> 4) - 8;
            acc += (float)lo * x[2 * k] + (float)hi * x[2 * k + 1];
        }
        y[i] = acc * scales[i];
    }
    return 0;
}

/* 3. GGML-style block-scaled & ternary dot products */
double nq_vec_dot_q8_0(size_t n_blocks, const float *a_scales, const int8_t *a_qs,
                       const float *b_scales, const int8_t *b_qs) {
    double sum = 0.0;
    for (size_t b = 0; b < n_blocks; ++b) {
        int32_t isum = 0;
        const int8_t *aq = a_qs + b * 32;
        const int8_t *bq = b_qs + b * 32;
        for (size_t i = 0; i < 32; ++i) isum += (int32_t)aq[i] * (int32_t)bq[i];
        sum += (double)isum * (double)a_scales[b] * (double)b_scales[b];
    }
    return sum;
}

double nq_vec_dot_q4_0(size_t n_blocks, const float *w_scales, const uint8_t *w_qs, const float *x) {
    double sum = 0.0;
    for (size_t b = 0; b < n_blocks; ++b) {
        float bsum = 0.0f;
        const uint8_t *wq = w_qs + b * 16;
        const float *xb = x + b * 32;
        for (size_t i = 0; i < 16; ++i) {
            int lo = (int)(wq[i] & 0x0Fu) - 8;
            int hi = (int)(wq[i] >> 4) - 8;
            bsum += (float)lo * xb[i] + (float)hi * xb[i + 16];
        }
        sum += (double)bsum * (double)w_scales[b];
    }
    return sum;
}

double nq_vec_dot_tq1_0(size_t n_blocks, const float *w_scales, const uint8_t *w_trits, const float *x) {
    /* 4 ternary weights per byte (2 bits each: 0->-1, 1->0, 2->+1), 32 weights = 8 bytes per block */
    double sum = 0.0;
    for (size_t b = 0; b < n_blocks; ++b) {
        float bsum = 0.0f;
        const uint8_t *wt = w_trits + b * 8;
        const float *xb = x + b * 32;
        for (size_t i = 0; i < 8; ++i) {
            uint8_t byte = wt[i];
            for (size_t sub = 0; sub < 4; ++sub) {
                int code = (byte >> (sub * 2)) & 0x03;
                float w = (code == 0) ? -1.0f : (code == 2 ? 1.0f : 0.0f);
                bsum += w * xb[i * 4 + sub];
            }
        }
        sum += (double)bsum * (double)w_scales[b];
    }
    return sum;
}

/* 4. Lookup-table & weight-regrouped kernels (T-MAC / TL1 / I2_S style) */
void nq_lut_build_4x2bit(const float *x4, float *lut16) {
    /* Precomputes all 16 partial sums for 4 binary/ternary activations: bit j=0 -> -x[j], j=1 -> +x[j] */
    for (int idx = 0; idx < 16; ++idx) {
        float s = 0.0f;
        s += (idx & 1) ? x4[0] : -x4[0];
        s += (idx & 2) ? x4[1] : -x4[1];
        s += (idx & 4) ? x4[2] : -x4[2];
        s += (idx & 8) ? x4[3] : -x4[3];
        lut16[idx] = s;
    }
}

int64_t nq_lut_ternary_gemv(size_t M, size_t K, const uint8_t * __restrict__ W_4bit_packed,
                            const float * __restrict__ scales, const float * __restrict__ x, float * __restrict__ y) {
    if (!W_4bit_packed || !scales || !x || !y || (K % 4) != 0) return -1;
    size_t groups = K / 4;
    float *luts = (float *)malloc(groups * 16 * sizeof(float));
    if (!luts) return -2;
    for (size_t g = 0; g < groups; ++g) {
        nq_lut_build_4x2bit(x + g * 4, luts + g * 16);
    }
    /* Each group of 4 weights is packed as a 4-bit LUT index (2 groups per byte) */
    for (size_t i = 0; i < M; ++i) {
        const uint8_t * __restrict__ wrow = W_4bit_packed + i * ((groups + 1) / 2);
        float acc = 0.0f;
        for (size_t g = 0; g < groups; ++g) {
            uint8_t byte = wrow[g / 2];
            uint8_t idx = (g & 1) ? (byte >> 4) : (byte & 0x0Fu);
            acc += luts[g * 16 + idx];
        }
        y[i] = acc * scales[i];
    }
    free(luts);
    return 0;
}
