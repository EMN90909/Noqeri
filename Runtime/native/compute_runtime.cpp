#include "noqeri/compute_runtime.h"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <vector>
#include <condition_variable>
#include <chrono>
#include <mutex>
#include <new>
#if defined(_MSC_VER)
#include <malloc.h>
#include <intrin.h>
#endif
struct nq_compute_event { std::atomic<size_t> references{1}; std::mutex mutex; std::condition_variable condition; bool signaled=false; };
#include "noqeri/compute_features.hpp"
extern "C" nq_compute_feature_mask nq_compute_cpu_features(void){return noe::compute::detail::cpuFeatures();}
extern "C" void *nq_compute_aligned_alloc(size_t alignment,size_t bytes){
    if(alignment<sizeof(void*)||(alignment&(alignment-1))||!bytes)return nullptr;
#if defined(_MSC_VER)
    return _aligned_malloc(bytes,alignment);
#else
    void *p=nullptr;return posix_memalign(&p,alignment,bytes)==0?p:nullptr;
#endif
}
extern "C" void nq_compute_aligned_free(void *p){
#if defined(_MSC_VER)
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
