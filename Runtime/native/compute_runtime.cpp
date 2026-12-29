#include "noqeri/compute_runtime.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <new>
#if defined(_WIN32)
#include <malloc.h>
#endif
#if defined(_MSC_VER)
#include <intrin.h>
#endif
struct nq_compute_event { std::atomic<size_t> references{1}; std::mutex mutex; std::condition_variable condition; bool signaled=false; };
#include "noqeri/compute_features.hpp"
extern "C" nq_compute_feature_mask nq_compute_cpu_features(void){return noe::compute::detail::cpuFeatures();}
extern "C" void *nq_compute_aligned_alloc(size_t alignment,size_t bytes){
    if(alignment<sizeof(void*)||(alignment&(alignment-1))||!bytes)return nullptr;
#if defined(_WIN32)
    return _aligned_malloc(bytes,alignment);
#else
    void *p=nullptr;return posix_memalign(&p,alignment,bytes)==0?p:nullptr;
#endif
}
extern "C" void nq_compute_aligned_free(void *p){
#if defined(_WIN32)
    _aligned_free(p);
#else
    std::free(p);
#endif
}
namespace {
thread_local bool insideComputeCallback=false;
struct ParallelJob {
    size_t begin,end,grain,chunks;
    nq_compute_parallel_fn fn;
    void* context;
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    void work() noexcept {
        struct Guard {
            bool previous=insideComputeCallback;
            Guard(){insideComputeCallback=true;}
            ~Guard(){insideComputeCallback=previous;}
        } guard;
        try{
            while(!failed.load()){
                size_t index=next.load();
                do{if(index>=chunks)return;}while(!next.compare_exchange_weak(index,index+1));
                const size_t b=begin+index*grain;
                fn(b,b+std::min(grain,end-b),context);
            }
        }catch(...){failed.store(true);}
    }
};
class WorkerPool {
    std::mutex submitMutex,mutex;
    std::condition_variable available,done;
    std::vector<std::thread> threads;
    size_t epoch=0,pending=0;
    bool stopping=false;
    std::atomic<size_t> atomicEpoch{0};
    std::atomic<bool> atomicStopping{false};
    ParallelJob* current=nullptr;
    static inline void spinRelax() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
        _mm_pause();
#elif defined(_MSC_VER) && defined(_M_ARM64)
        __yield();
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
        __asm__ __volatile__("pause" ::: "memory");
#elif (defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__)
        __asm__ __volatile__("yield" ::: "memory");
#else
        std::atomic_signal_fence(std::memory_order_acq_rel);
#endif
    }
    void worker(){
        size_t seen=0;
        for(;;){
            for(unsigned spin=0;spin<256;++spin){
                if(atomicStopping.load(std::memory_order_acquire))return;
                if(atomicEpoch.load(std::memory_order_acquire)!=seen)break;
                spinRelax();
            }
            std::unique_lock<std::mutex> lock(mutex);
            available.wait(lock,[&]{return stopping||epoch!=seen;});
            if(stopping)return;
            seen=epoch;
            auto* job=current;
            lock.unlock();
            job->work();
            lock.lock();
            if(--pending==0)done.notify_one();
        }
    }
public:
    WorkerPool(){
        const auto count=std::min(32u,std::max(1u,std::thread::hardware_concurrency()));
        // Partial pool creation is usable. The caller always participates.
        try{for(unsigned i=1;i<count;++i)threads.emplace_back([this]{worker();});}
        catch(...){}
    }
    ~WorkerPool(){
        {std::lock_guard<std::mutex> lock(mutex);stopping=true;atomicStopping.store(true,std::memory_order_release);}
        available.notify_all();
        for(auto& thread:threads)thread.join();
    }
    void run(ParallelJob& job){
        // A nested or concurrent submission may execute on its caller.
        // Never block a callback waiting for the same pool's submission lock.
        if(insideComputeCallback||threads.empty()||job.chunks==1){job.work();return;}
        std::unique_lock<std::mutex> submit(submitMutex,std::try_to_lock);
        if(!submit.owns_lock()){job.work();return;}
        {
            std::lock_guard<std::mutex> lock(mutex);
            current=&job;pending=threads.size();++epoch;
            atomicEpoch.store(epoch,std::memory_order_release);
        }
        available.notify_all();
        job.work();
        std::unique_lock<std::mutex> lock(mutex);
        done.wait(lock,[&]{return pending==0;});
        current=nullptr;
    }
};
}
extern "C" int nq_compute_parallel_for(size_t begin,size_t end,size_t grain,nq_compute_parallel_fn fn,void *ctx){
    if(!fn||end<begin||!grain)return -1;
    const size_t count=end-begin;
    const size_t chunks=count/grain+(count%grain?1:0);
    if(!chunks)return 0;
    ParallelJob job{begin,end,grain,chunks,fn,ctx};
    try{
        if(insideComputeCallback||chunks==1)job.work();
        else{static WorkerPool pool;pool.run(job);}
    }catch(...){return -2;}
    return job.failed.load()?-2:0;
}
extern "C" nq_compute_event *nq_compute_event_create(void){return new(std::nothrow)nq_compute_event{};}
extern "C" void nq_compute_event_signal(nq_compute_event *event){if(!event)return;{std::lock_guard<std::mutex> lock(event->mutex);event->signaled=true;}event->condition.notify_all();}
extern "C" int nq_compute_event_wait(nq_compute_event *event,uint64_t timeout_ns){
    if(!event)return -1;std::unique_lock<std::mutex> lock(event->mutex);
    if(timeout_ns==UINT64_MAX){event->condition.wait(lock,[&]{return event->signaled;});return 0;}
    // Avoid signed duration and deadline overflow for very long finite waits.
    constexpr uint64_t slice=86400000000000ull;
    while(timeout_ns>slice){
        if(event->condition.wait_for(lock,std::chrono::nanoseconds(slice),[&]{return event->signaled;}))return 0;
        timeout_ns-=slice;
    }
    return event->condition.wait_for(lock,std::chrono::nanoseconds(timeout_ns),[&]{return event->signaled;})?0:1;
}
extern "C" int nq_compute_event_retain(nq_compute_event *event){
    if(!event)return -1;
    auto count=event->references.load();
    do{if(!count||count==SIZE_MAX)return -1;}
    while(!event->references.compare_exchange_weak(count,count+1));
    return 0;
}
extern "C" void nq_compute_event_destroy(nq_compute_event *event){
    if(event&&event->references.fetch_sub(1)==1)delete event;
}
extern "C" uint64_t nq_compute_monotonic_ns(void){const auto now=std::chrono::steady_clock::now().time_since_epoch();return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());}

extern "C" uint64_t nq_swarm_thread_token(void){static std::atomic<uint64_t> next{1};thread_local const uint64_t token=next.fetch_add(1,std::memory_order_relaxed);return token;}

namespace {

inline float apply_act_f32(float x, int act) noexcept {
    if (act == NQ_ACT_RELU) return x > 0.0f ? x : 0.0f;
    if (act == NQ_ACT_GELU) {
        constexpr float kSqrt2OverPi = 0.7978845608028654f;
        const float x3 = x * x * x;
        return 0.5f * x * (1.0f + std::tanh(kSqrt2OverPi * (x + 0.044715f * x3)));
    }
    if (act == NQ_ACT_SILU) {
        return x / (1.0f + std::exp(-x));
    }
    return x;
}

inline double apply_act_f64(double x, int act) noexcept {
    if (act == NQ_ACT_RELU) return x > 0.0 ? x : 0.0;
    if (act == NQ_ACT_GELU) {
        constexpr double kSqrt2OverPi = 0.7978845608028654;
        const double x3 = x * x * x;
        return 0.5 * x * (1.0 + std::tanh(kSqrt2OverPi * (x + 0.044715 * x3)));
    }
    if (act == NQ_ACT_SILU) {
        return x / (1.0 + std::exp(-x));
    }
    return x;
}

inline float bf16_to_f32(uint16_t h) noexcept {
    uint32_t u = static_cast<uint32_t>(h) << 16;
    float f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

inline float f16_to_f32(uint16_t h) noexcept {
    const uint32_t sign = (static_cast<uint32_t>(h) & 0x8000u) << 16;
    const uint32_t exp = (static_cast<uint32_t>(h) >> 10) & 0x1Fu;
    const uint32_t mant = static_cast<uint32_t>(h) & 0x3FFu;
    uint32_t u = 0;
    if (exp == 0) {
        if (mant == 0) {
            u = sign;
        } else {
            uint32_t m = mant;
            uint32_t e = 127u - 14u;
            while ((m & 0x400u) == 0) { m <<= 1; --e; }
            u = sign | (e << 23) | ((m & 0x3FFu) << 13);
        }
    } else if (exp == 31u) {
        u = sign | 0x7F800000u | (mant << 13);
    } else {
        u = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

template <typename T, typename Loader>
void pack_b_panel(size_t kc, size_t nc, const T* B, size_t ldb, int transB, size_t k0, size_t j0,
                  double* packB, size_t nr, Loader load) noexcept {
    for (size_t jr = 0; jr < nc; jr += nr) {
        const size_t n_cur = std::min(nr, nc - jr);
        double* dst = packB + jr * kc;
        for (size_t p = 0; p < kc; ++p) {
            const size_t k = k0 + p;
            if (!transB) {
                const T* row = B + k * ldb + (j0 + jr);
                for (size_t jj = 0; jj < n_cur; ++jj) dst[p * nr + jj] = load(row[jj]);
            } else {
                for (size_t jj = 0; jj < n_cur; ++jj) dst[p * nr + jj] = load(B[(j0 + jr + jj) * ldb + k]);
            }
            for (size_t jj = n_cur; jj < nr; ++jj) dst[p * nr + jj] = 0.0;
        }
    }
}

template <typename T, typename Loader>
void pack_b_panel_f32(size_t kc, size_t nc, const T* B, size_t ldb, int transB, size_t k0, size_t j0,
                      float* packB, size_t nr, Loader load) noexcept {
    for (size_t jr = 0; jr < nc; jr += nr) {
        const size_t n_cur = std::min(nr, nc - jr);
        float* dst = packB + jr * kc;
        for (size_t p = 0; p < kc; ++p) {
            const size_t k = k0 + p;
            if (!transB) {
                const T* row = B + k * ldb + (j0 + jr);
                for (size_t jj = 0; jj < n_cur; ++jj) dst[p * nr + jj] = load(row[jj]);
            } else {
                for (size_t jj = 0; jj < n_cur; ++jj) dst[p * nr + jj] = load(B[(j0 + jr + jj) * ldb + k]);
            }
            for (size_t jj = n_cur; jj < nr; ++jj) dst[p * nr + jj] = 0.0f;
        }
    }
}

template <typename TA, typename TB, typename LoadA, typename LoadB>
int gemm_f32_impl(size_t M, size_t N, size_t K,
                  float alpha, const TA* A, size_t lda, int transA,
                  const TB* B, size_t ldb, int transB,
                  float beta, float* C, size_t ldc,
                  const float* bias, int activation,
                  LoadA loadA, LoadB loadB) {
    if (!M || !N) return 0;
    if ((!A || !B) && K > 0) return -1;
    if (!C) return -1;
    constexpr size_t MC = 64, NC = 256, KC = 256;
    constexpr size_t MR = 4, NR = 16;

    // Scale C by beta once up front (and handle K == 0 / epilogue)
    for (size_t i = 0; i < M; ++i) {
        float* c_row = C + i * ldc;
        if (beta == 0.0f) {
            for (size_t j = 0; j < N; ++j) c_row[j] = 0.0f;
        } else if (beta != 1.0f) {
            for (size_t j = 0; j < N; ++j) c_row[j] *= beta;
        }
    }

    if (K > 0 && alpha != 0.0f) {
        for (size_t j0 = 0; j0 < N; j0 += NC) {
            const size_t nc = std::min(NC, N - j0);
            const size_t nc_pad = ((nc + NR - 1) / NR) * NR;
            for (size_t k0 = 0; k0 < K; k0 += KC) {
                const size_t kc = std::min(KC, K - k0);
                std::vector<float> packB_vec(kc * nc_pad, 0.0f);
                float* packB = packB_vec.data();
                pack_b_panel_f32(kc, nc, B, ldb, transB, k0, j0, packB, NR, loadB);

                auto work_rows = [&](size_t m_begin, size_t m_end) {
                    alignas(64) float packA[MC * KC];
                    for (size_t i0 = m_begin; i0 < m_end; i0 += MC) {
                        const size_t mc = std::min(MC, m_end - i0);
                        // Pack A tile [mc x kc] contiguously
                        for (size_t ii = 0; ii < mc; ++ii) {
                            float* dst = packA + ii * kc;
                            if (!transA) {
                                const TA* src = A + (i0 + ii) * lda + k0;
                                for (size_t p = 0; p < kc; ++p) dst[p] = loadA(src[p]);
                            } else {
                                for (size_t p = 0; p < kc; ++p) dst[p] = loadA(A[(k0 + p) * lda + (i0 + ii)]);
                            }
                        }
                        // Micro-kernel loops: 4 x 16 register blocking
                        for (size_t ii = 0; ii < mc; ii += MR) {
                            const size_t m_cur = std::min(MR, mc - ii);
                            for (size_t jr = 0; jr < nc; jr += NR) {
                                const size_t n_cur = std::min(NR, nc - jr);
                                const float* bp = packB + jr * kc;
                                if (m_cur == MR && n_cur == NR) {
                                    alignas(64) float acc[4][16] = {};
                                    const float* a0 = packA + (ii + 0) * kc;
                                    const float* a1 = packA + (ii + 1) * kc;
                                    const float* a2 = packA + (ii + 2) * kc;
                                    const float* a3 = packA + (ii + 3) * kc;
                                    for (size_t p = 0; p < kc; ++p) {
                                        const float* b_row = bp + p * NR;
                                        const float v0 = a0[p], v1 = a1[p], v2 = a2[p], v3 = a3[p];
                                        for (size_t jj = 0; jj < 16; ++jj) {
                                            const float bval = b_row[jj];
                                            acc[0][jj] += v0 * bval;
                                            acc[1][jj] += v1 * bval;
                                            acc[2][jj] += v2 * bval;
                                            acc[3][jj] += v3 * bval;
                                        }
                                    }
                                    for (size_t r = 0; r < 4; ++r) {
                                        float* c_row = C + (i0 + ii + r) * ldc + (j0 + jr);
                                        for (size_t jj = 0; jj < 16; ++jj) {
                                            c_row[jj] += alpha * acc[r][jj];
                                        }
                                    }
                                } else {
                                    for (size_t r = 0; r < m_cur; ++r) {
                                        const float* ap = packA + (ii + r) * kc;
                                        float* c_row = C + (i0 + ii + r) * ldc + (j0 + jr);
                                        alignas(64) float acc[16] = {};
                                        for (size_t p = 0; p < kc; ++p) {
                                            const float av = ap[p];
                                            const float* b_row = bp + p * NR;
                                            for (size_t jj = 0; jj < n_cur; ++jj) acc[jj] += av * b_row[jj];
                                        }
                                        for (size_t jj = 0; jj < n_cur; ++jj) c_row[jj] += alpha * acc[jj];
                                    }
                                }
                            }
                        }
                    }
                };

                if (M >= 64 && M * N * K >= 262144) {
                    struct Ctx { decltype(work_rows)* fn; } ctx{&work_rows};
                    nq_compute_parallel_for(0, M, MC, [](size_t b, size_t e, void* p) {
                        (*static_cast<Ctx*>(p)->fn)(b, e);
                    }, &ctx);
                } else {
                    work_rows(0, M);
                }
            }
        }
    }

    if (bias || activation != NQ_ACT_NONE) {
        for (size_t i = 0; i < M; ++i) {
            float* c_row = C + i * ldc;
            for (size_t j = 0; j < N; ++j) {
                float v = c_row[j] + (bias ? bias[j] : 0.0f);
                if (activation != NQ_ACT_NONE) v = apply_act_f32(v, activation);
                c_row[j] = v;
            }
        }
    }
    return 0;
}

} // namespace

extern "C" int nq_compute_gemm_f32(size_t M, size_t N, size_t K,
                                   float alpha, const float *A, size_t lda, int transA,
                                   const float *B, size_t ldb, int transB,
                                   float beta, float *C, size_t ldc,
                                   const float *bias, int activation) {
    auto id = [](float x) noexcept { return x; };
    return gemm_f32_impl(M, N, K, alpha, A, lda, transA, B, ldb, transB, beta, C, ldc, bias, activation, id, id);
}

extern "C" int nq_compute_gemm_bf16_f32(size_t M, size_t N, size_t K,
                                        float alpha, const uint16_t *A, size_t lda, int transA,
                                        const uint16_t *B, size_t ldb, int transB,
                                        float beta, float *C, size_t ldc,
                                        const float *bias, int activation) {
    return gemm_f32_impl(M, N, K, alpha, A, lda, transA, B, ldb, transB, beta, C, ldc, bias, activation, bf16_to_f32, bf16_to_f32);
}

extern "C" int nq_compute_gemm_f16_f32(size_t M, size_t N, size_t K,
                                       float alpha, const uint16_t *A, size_t lda, int transA,
                                       const uint16_t *B, size_t ldb, int transB,
                                       float beta, float *C, size_t ldc,
                                       const float *bias, int activation) {
    return gemm_f32_impl(M, N, K, alpha, A, lda, transA, B, ldb, transB, beta, C, ldc, bias, activation, f16_to_f32, f16_to_f32);
}

extern "C" int nq_compute_gemm_f64(size_t M, size_t N, size_t K,
                                   double alpha, const double *A, size_t lda, int transA,
                                   const double *B, size_t ldb, int transB,
                                   double beta, double *C, size_t ldc,
                                   const double *bias, int activation) {
    if (!M || !N) return 0;
    if ((!A || !B) && K > 0) return -1;
    if (!C) return -1;
    constexpr size_t MC = 64, NC = 256, KC = 256;
    constexpr size_t MR = 4, NR = 8;

    for (size_t i = 0; i < M; ++i) {
        double* c_row = C + i * ldc;
        if (beta == 0.0) {
            for (size_t j = 0; j < N; ++j) c_row[j] = 0.0;
        } else if (beta != 1.0) {
            for (size_t j = 0; j < N; ++j) c_row[j] *= beta;
        }
    }

    if (K > 0 && alpha != 0.0) {
        auto id = [](double x) noexcept { return x; };
        for (size_t j0 = 0; j0 < N; j0 += NC) {
            const size_t nc = std::min(NC, N - j0);
            const size_t nc_pad = ((nc + NR - 1) / NR) * NR;
            for (size_t k0 = 0; k0 < K; k0 += KC) {
                const size_t kc = std::min(KC, K - k0);
                std::vector<double> packB_vec(kc * nc_pad, 0.0);
                double* packB = packB_vec.data();
                pack_b_panel(kc, nc, B, ldb, transB, k0, j0, packB, NR, id);

                auto work_rows = [&](size_t m_begin, size_t m_end) {
                    alignas(64) double packA[MC * KC];
                    for (size_t i0 = m_begin; i0 < m_end; i0 += MC) {
                        const size_t mc = std::min(MC, m_end - i0);
                        for (size_t ii = 0; ii < mc; ++ii) {
                            double* dst = packA + ii * kc;
                            if (!transA) {
                                const double* src = A + (i0 + ii) * lda + k0;
                                for (size_t p = 0; p < kc; ++p) dst[p] = src[p];
                            } else {
                                for (size_t p = 0; p < kc; ++p) dst[p] = A[(k0 + p) * lda + (i0 + ii)];
                            }
                        }
                        for (size_t ii = 0; ii < mc; ii += MR) {
                            const size_t m_cur = std::min(MR, mc - ii);
                            for (size_t jr = 0; jr < nc; jr += NR) {
                                const size_t n_cur = std::min(NR, nc - jr);
                                const double* bp = packB + jr * kc;
                                if (m_cur == MR && n_cur == NR) {
                                    alignas(64) double acc[4][8] = {};
                                    const double* a0 = packA + (ii + 0) * kc;
                                    const double* a1 = packA + (ii + 1) * kc;
                                    const double* a2 = packA + (ii + 2) * kc;
                                    const double* a3 = packA + (ii + 3) * kc;
                                    for (size_t p = 0; p < kc; ++p) {
                                        const double* b_row = bp + p * NR;
                                        const double v0 = a0[p], v1 = a1[p], v2 = a2[p], v3 = a3[p];
                                        for (size_t jj = 0; jj < 8; ++jj) {
                                            const double bval = b_row[jj];
                                            acc[0][jj] += v0 * bval;
                                            acc[1][jj] += v1 * bval;
                                            acc[2][jj] += v2 * bval;
                                            acc[3][jj] += v3 * bval;
                                        }
                                    }
                                    for (size_t r = 0; r < 4; ++r) {
                                        double* c_row = C + (i0 + ii + r) * ldc + (j0 + jr);
                                        for (size_t jj = 0; jj < 8; ++jj) {
                                            c_row[jj] += alpha * acc[r][jj];
                                        }
                                    }
                                } else {
                                    for (size_t r = 0; r < m_cur; ++r) {
                                        const double* ap = packA + (ii + r) * kc;
                                        double* c_row = C + (i0 + ii + r) * ldc + (j0 + jr);
                                        alignas(64) double acc[8] = {};
                                        for (size_t p = 0; p < kc; ++p) {
                                            const double av = ap[p];
                                            const double* b_row = bp + p * NR;
                                            for (size_t jj = 0; jj < n_cur; ++jj) acc[jj] += av * b_row[jj];
                                        }
                                        for (size_t jj = 0; jj < n_cur; ++jj) c_row[jj] += alpha * acc[jj];
                                    }
                                }
                            }
                        }
                    }
                };

                if (M >= 64 && M * N * K >= 262144) {
                    struct Ctx { decltype(work_rows)* fn; } ctx{&work_rows};
                    nq_compute_parallel_for(0, M, MC, [](size_t b, size_t e, void* p) {
                        (*static_cast<Ctx*>(p)->fn)(b, e);
                    }, &ctx);
                } else {
                    work_rows(0, M);
                }
            }
        }
    }

    if (bias || activation != NQ_ACT_NONE) {
        for (size_t i = 0; i < M; ++i) {
            double* c_row = C + i * ldc;
            for (size_t j = 0; j < N; ++j) {
                double v = c_row[j] + (bias ? bias[j] : 0.0);
                if (activation != NQ_ACT_NONE) v = apply_act_f64(v, activation);
                c_row[j] = v;
            }
        }
    }
    return 0;
}

extern "C" int nq_compute_gemm_batched_f32(size_t batch, size_t M, size_t N, size_t K,
                                           float alpha, const float *A, size_t strideA, size_t lda, int transA,
                                           const float *B, size_t strideB, size_t ldb, int transB,
                                           float beta, float *C, size_t strideC, size_t ldc,
                                           const float *bias, int activation) {
    for (size_t b = 0; b < batch; ++b) {
        const int rc = nq_compute_gemm_f32(M, N, K, alpha, A + b * strideA, lda, transA,
                                           B + b * strideB, ldb, transB, beta, C + b * strideC, ldc, bias, activation);
        if (rc != 0) return rc;
    }
    return 0;
}

extern "C" int nq_compute_gemm_batched_f64(size_t batch, size_t M, size_t N, size_t K,
                                           double alpha, const double *A, size_t strideA, size_t lda, int transA,
                                           const double *B, size_t strideB, size_t ldb, int transB,
                                           double beta, double *C, size_t strideC, size_t ldc,
                                           const double *bias, int activation) {
    for (size_t b = 0; b < batch; ++b) {
        const int rc = nq_compute_gemm_f64(M, N, K, alpha, A + b * strideA, lda, transA,
                                           B + b * strideB, ldb, transB, beta, C + b * strideC, ldc, bias, activation);
        if (rc != 0) return rc;
    }
    return 0;
}

namespace {
inline float act_deriv_f32(float z, int act) noexcept {
    if (act == NQ_ACT_RELU) return z > 0.0f ? 1.0f : 0.0f;
    if (act == NQ_ACT_GELU) {
        constexpr float kSqrt2OverPi = 0.7978845608028654f;
        const float z2 = z * z;
        const float u = kSqrt2OverPi * (z + 0.044715f * z2 * z);
        const float t = std::tanh(u);
        const float sech2 = 1.0f - t * t;
        const float du = kSqrt2OverPi * (1.0f + 3.0f * 0.044715f * z2);
        return 0.5f * (1.0f + t) + 0.5f * z * sech2 * du;
    }
    if (act == NQ_ACT_SILU) {
        const float s = 1.0f / (1.0f + std::exp(-z));
        return s * (1.0f + z * (1.0f - s));
    }
    return 1.0f;
}

inline double act_deriv_f64(double z, int act) noexcept {
    if (act == NQ_ACT_RELU) return z > 0.0 ? 1.0 : 0.0;
    if (act == NQ_ACT_GELU) {
        constexpr double kSqrt2OverPi = 0.7978845608028654;
        const double z2 = z * z;
        const double u = kSqrt2OverPi * (z + 0.044715 * z2 * z);
        const double t = std::tanh(u);
        const double sech2 = 1.0 - t * t;
        const double du = kSqrt2OverPi * (1.0 + 3.0 * 0.044715 * z2);
        return 0.5 * (1.0 + t) + 0.5 * z * sech2 * du;
    }
    if (act == NQ_ACT_SILU) {
        const double s = 1.0 / (1.0 + std::exp(-z));
        return s * (1.0 + z * (1.0 - s));
    }
    return 1.0;
}
} // namespace

extern "C" int nq_compute_act_backward_f32(size_t count, const float *dY, const float *Z, float *dZ, int activation) {
    if (!count) return 0;
    if (!dY || !dZ) return -1;
    if (activation != NQ_ACT_NONE && !Z) return -1;
    for (size_t i = 0; i < count; ++i) {
        dZ[i] = (activation == NQ_ACT_NONE) ? dY[i] : (dY[i] * act_deriv_f32(Z[i], activation));
    }
    return 0;
}

extern "C" int nq_compute_act_backward_f64(size_t count, const double *dY, const double *Z, double *dZ, int activation) {
    if (!count) return 0;
    if (!dY || !dZ) return -1;
    if (activation != NQ_ACT_NONE && !Z) return -1;
    for (size_t i = 0; i < count; ++i) {
        dZ[i] = (activation == NQ_ACT_NONE) ? dY[i] : (dY[i] * act_deriv_f64(Z[i], activation));
    }
    return 0;
}

extern "C" int nq_compute_gemm_backward_f32(size_t M, size_t N, size_t K,
                                            const float *A, size_t lda,
                                            const float *B, size_t ldb,
                                            const float *dY, size_t lddy,
                                            const float *Z, size_t ldz, int activation,
                                            float *dA, size_t ldda,
                                            float *dB, size_t lddb,
                                            float *dbias) {
    if (!M || !N) return 0;
    if (!dY) return -1;
    if (activation != NQ_ACT_NONE && !Z) return -1;
    std::vector<float> dZ_buf;
    const float* dZ = dY;
    size_t lddz = lddy;
    if (activation != NQ_ACT_NONE) {
        dZ_buf.resize(M * N);
        for (size_t i = 0; i < M; ++i) {
            const float* dy_row = dY + i * lddy;
            const float* z_row = Z + i * ldz;
            float* dz_row = dZ_buf.data() + i * N;
            for (size_t j = 0; j < N; ++j) dz_row[j] = dy_row[j] * act_deriv_f32(z_row[j], activation);
        }
        dZ = dZ_buf.data();
        lddz = N;
    }
    if (dbias) {
        for (size_t j = 0; j < N; ++j) dbias[j] = 0.0f;
        for (size_t i = 0; i < M; ++i) {
            const float* dz_row = dZ + i * lddz;
            for (size_t j = 0; j < N; ++j) dbias[j] += dz_row[j];
        }
    }
    if (dA) {
        if (!B) return -1;
        const int rc = nq_compute_gemm_f32(M, K, N, 1.0f, dZ, lddz, 0, B, ldb, 1, 0.0f, dA, ldda, nullptr, NQ_ACT_NONE);
        if (rc != 0) return rc;
    }
    if (dB) {
        if (!A) return -1;
        const int rc = nq_compute_gemm_f32(K, N, M, 1.0f, A, lda, 1, dZ, lddz, 0, 0.0f, dB, lddb, nullptr, NQ_ACT_NONE);
        if (rc != 0) return rc;
    }
    return 0;
}

extern "C" int nq_compute_gemm_backward_f64(size_t M, size_t N, size_t K,
                                            const double *A, size_t lda,
                                            const double *B, size_t ldb,
                                            const double *dY, size_t lddy,
                                            const double *Z, size_t ldz, int activation,
                                            double *dA, size_t ldda,
                                            double *dB, size_t lddb,
                                            double *dbias) {
    if (!M || !N) return 0;
    if (!dY) return -1;
    if (activation != NQ_ACT_NONE && !Z) return -1;
    std::vector<double> dZ_buf;
    const double* dZ = dY;
    size_t lddz = lddy;
    if (activation != NQ_ACT_NONE) {
        dZ_buf.resize(M * N);
        for (size_t i = 0; i < M; ++i) {
            const double* dy_row = dY + i * lddy;
            const double* z_row = Z + i * ldz;
            double* dz_row = dZ_buf.data() + i * N;
            for (size_t j = 0; j < N; ++j) dz_row[j] = dy_row[j] * act_deriv_f64(z_row[j], activation);
        }
        dZ = dZ_buf.data();
        lddz = N;
    }
    if (dbias) {
        for (size_t j = 0; j < N; ++j) dbias[j] = 0.0;
        for (size_t i = 0; i < M; ++i) {
            const double* dz_row = dZ + i * lddz;
            for (size_t j = 0; j < N; ++j) dbias[j] += dz_row[j];
        }
    }
    if (dA) {
        if (!B) return -1;
        const int rc = nq_compute_gemm_f64(M, K, N, 1.0, dZ, lddz, 0, B, ldb, 1, 0.0, dA, ldda, nullptr, NQ_ACT_NONE);
        if (rc != 0) return rc;
    }
    if (dB) {
        if (!A) return -1;
        const int rc = nq_compute_gemm_f64(K, N, M, 1.0, A, lda, 1, dZ, lddz, 0, 0.0, dB, lddb, nullptr, NQ_ACT_NONE);
        if (rc != 0) return rc;
    }
    return 0;
}


