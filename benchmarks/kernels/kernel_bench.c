/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/resource.h>
#include "noqeri/kernel_families.h"

int main(void) {
    uint64_t isa = nq_kernel_detect_isa();
    printf("ISA mask=0x%llx (SSE4.2=%d AVX2=%d FMA=%d AVX512F=%d NEON=%d)\n",
           (unsigned long long)isa,
           !!(isa & NQ_KF_ISA_SSE42),
           !!(isa & NQ_KF_ISA_AVX2),
           !!(isa & NQ_KF_ISA_FMA),
           !!(isa & NQ_KF_ISA_AVX512F),
           !!(isa & NQ_KF_ISA_NEON));

    /* 1. 256x256x256 cache-blocked F32 GEMM + SiLU fusion */
    const size_t N = 256;
    float *A = (float *)nq_kf_aligned_alloc(64, N * N * sizeof(float));
    float *B = (float *)nq_kf_aligned_alloc(64, N * N * sizeof(float));
    float *C = (float *)nq_kf_aligned_alloc(64, N * N * sizeof(float));
    for (size_t i = 0; i < N * N; ++i) { A[i] = 0.01f * (float)(i % 17); B[i] = 0.02f * (float)(i % 13); C[i] = 0.0f; }

    uint64_t t0 = nq_kf_now_ns();
    for (int it = 0; it < 10; ++it) {
        nq_kernel_gemm_f32(N, N, N, 1.0f, A, N, B, N, 0.0f, C, N, NULL, NQ_KF_ACT_SILU);
    }
    uint64_t t1 = nq_kf_now_ns();
    double gemm_s = (double)(t1 - t0) * 1e-9;
    double gflops = (2.0 * (double)N * N * N * 10.0) / (gemm_s * 1e9);
    printf("Tiled F32 GEMM+SiLU (256x256x256 x10): %.2f ms (%.2f GFLOP/s)\n", gemm_s * 1e3, gflops);

    /* 2. Q8_0 vs T-MAC LUT Ternary GEMV (M=1024, K=1024) */
    const size_t M = 1024, K = 1024;
    uint8_t *w_lut = (uint8_t *)nq_kf_aligned_alloc(64, M * (K / 8));
    float *scales = (float *)nq_kf_aligned_alloc(64, M * sizeof(float));
    float *x = (float *)nq_kf_aligned_alloc(64, K * sizeof(float));
    float *y = (float *)nq_kf_aligned_alloc(64, M * sizeof(float));
    memset(w_lut, 0x5A, M * (K / 8));
    for (size_t i = 0; i < M; ++i) scales[i] = 0.5f;
    for (size_t k = 0; k < K; ++k) x[k] = 0.1f * (float)(k % 7);

    uint64_t t2 = nq_kf_now_ns();
    for (int it = 0; it < 50; ++it) {
        nq_lut_ternary_gemv(M, K, w_lut, scales, x, y);
    }
    uint64_t t3 = nq_kf_now_ns();
    double lut_s = (double)(t3 - t2) * 1e-9;
    printf("T-MAC LUT Ternary GEMV (1024x1024 x50): %.2f ms (%.2f M weights/ms)\n",
           lut_s * 1e3, ((double)M * K * 50.0) / (lut_s * 1e9));

    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    printf("Peak RSS: %.2f MiB | Minor faults: %ld | Major faults: %ld\n",
           (double)ru.ru_maxrss / 1024.0, ru.ru_minflt, ru.ru_majflt);

    nq_kf_aligned_free(A); nq_kf_aligned_free(B); nq_kf_aligned_free(C);
    nq_kf_aligned_free(w_lut); nq_kf_aligned_free(scales); nq_kf_aligned_free(x); nq_kf_aligned_free(y);
    return 0;
}
