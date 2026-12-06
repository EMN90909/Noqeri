#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint64_t nq_compute_feature_mask;
enum {
    NQ_COMPUTE_SSE42=1ull<<0, NQ_COMPUTE_AVX2=1ull<<1, NQ_COMPUTE_AVX512F=1ull<<2,
    NQ_COMPUTE_FMA=1ull<<3, NQ_COMPUTE_F16C=1ull<<4, NQ_COMPUTE_NEON=1ull<<5,
    NQ_COMPUTE_SVE=1ull<<6, NQ_COMPUTE_SSE2=1ull<<7, NQ_COMPUTE_AVX10=1ull<<8,
    NQ_COMPUTE_SVE2=1ull<<9, NQ_COMPUTE_RVV=1ull<<10
};
nq_compute_feature_mask nq_compute_cpu_features(void);
void *nq_compute_aligned_alloc(size_t alignment,size_t bytes);
void nq_compute_aligned_free(void *memory);
typedef void (*nq_compute_parallel_fn)(size_t begin,size_t end,void *context);
int nq_compute_parallel_for(size_t begin,size_t end,size_t grain,nq_compute_parallel_fn function,void *context);
typedef struct nq_compute_event nq_compute_event;
nq_compute_event *nq_compute_event_create(void);
void nq_compute_event_signal(nq_compute_event *event);
int nq_compute_event_wait(nq_compute_event *event,uint64_t timeout_ns);
/* Retain an already-owned event before passing it to another thread.
 * Every retained reference must be released by destroy. Callers must own a
 * reference throughout wait/signal; retaining an expired pointer is invalid.
 */
int nq_compute_event_retain(nq_compute_event *event);
void nq_compute_event_destroy(nq_compute_event *event);
uint64_t nq_compute_monotonic_ns(void);
/* Unique token for the lifetime of a participating native thread. */
uint64_t nq_swarm_thread_token(void);

enum {
    NQ_ACT_NONE = 0,
    NQ_ACT_RELU = 1,
    NQ_ACT_GELU = 2,
    NQ_ACT_SILU = 3
};

int nq_compute_gemm_f32(size_t M, size_t N, size_t K,
                        float alpha, const float *A, size_t lda, int transA,
                        const float *B, size_t ldb, int transB,
                        float beta, float *C, size_t ldc,
                        const float *bias, int activation);

int nq_compute_gemm_f64(size_t M, size_t N, size_t K,
                        double alpha, const double *A, size_t lda, int transA,
                        const double *B, size_t ldb, int transB,
                        double beta, double *C, size_t ldc,
                        const double *bias, int activation);

int nq_compute_gemm_bf16_f32(size_t M, size_t N, size_t K,
                             float alpha, const uint16_t *A, size_t lda, int transA,
                             const uint16_t *B, size_t ldb, int transB,
                             float beta, float *C, size_t ldc,
                             const float *bias, int activation);

int nq_compute_gemm_f16_f32(size_t M, size_t N, size_t K,
                            float alpha, const uint16_t *A, size_t lda, int transA,
                            const uint16_t *B, size_t ldb, int transB,
                            float beta, float *C, size_t ldc,
                            const float *bias, int activation);

int nq_compute_gemm_batched_f32(size_t batch, size_t M, size_t N, size_t K,
                                float alpha, const float *A, size_t strideA, size_t lda, int transA,
                                const float *B, size_t strideB, size_t ldb, int transB,
                                float beta, float *C, size_t strideC, size_t ldc,
                                const float *bias, int activation);

int nq_compute_gemm_batched_f64(size_t batch, size_t M, size_t N, size_t K,
                                double alpha, const double *A, size_t strideA, size_t lda, int transA,
                                const double *B, size_t strideB, size_t ldb, int transB,
                                double beta, double *C, size_t strideC, size_t ldc,
                                const double *bias, int activation);

int nq_compute_act_backward_f32(size_t count, const float *dY, const float *Z, float *dZ, int activation);
int nq_compute_act_backward_f64(size_t count, const double *dY, const double *Z, double *dZ, int activation);

int nq_compute_gemm_backward_f32(size_t M, size_t N, size_t K,
                                 const float *A, size_t lda,
                                 const float *B, size_t ldb,
                                 const float *dY, size_t lddy,
                                 const float *Z, size_t ldz, int activation,
                                 float *dA, size_t ldda,
                                 float *dB, size_t lddb,
                                 float *dbias);

int nq_compute_gemm_backward_f64(size_t M, size_t N, size_t K,
                                 const double *A, size_t lda,
                                 const double *B, size_t ldb,
                                 const double *dY, size_t lddy,
                                 const double *Z, size_t ldz, int activation,
                                 double *dA, size_t ldda,
                                 double *dB, size_t lddb,
                                 double *dbias);
#ifdef __cplusplus
}
#endif
