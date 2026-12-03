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
#endif
struct nq_compute_event { std::mutex mutex; std::condition_variable condition; bool signaled=false; };
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif
extern "C" nq_compute_feature_mask nq_compute_cpu_features(void){
    nq_compute_feature_mask mask=0;
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int r[4]; __cpuidex(r,1,0); unsigned c=static_cast<unsigned>(r[2]);
    const bool osx=(c&(1u<<27))!=0; bool avx=osx&&(c&(1u<<28));
    if (osx) avx=avx&&((_xgetbv(0)&6)==6);
    if(c&(1u<<20)) mask|=NQ_COMPUTE_SSE42;
    if(avx&&(c&(1u<<12))) mask|=NQ_COMPUTE_FMA;
    if(avx&&(c&(1u<<29))) mask|=NQ_COMPUTE_F16C;
    if(avx){__cpuidex(r,7,0);unsigned b=static_cast<unsigned>(r[1]);if(b&(1u<<5))mask|=NQ_COMPUTE_AVX2;if((b&(1u<<16))&&((_xgetbv(0)&0xe6)==0xe6))mask|=NQ_COMPUTE_AVX512F;}
#elif defined(__x86_64__) || defined(__i386__)
    unsigned a=0,b=0,c=0,d=0;
    if(__get_cpuid(1,&a,&b,&c,&d)){if(c&(1u<<20))mask|=NQ_COMPUTE_SSE42;const bool osx=c&(1u<<27);bool avx=osx&&(c&(1u<<28));unsigned x=0,y=0;if(osx){__asm__ volatile("xgetbv":"=a"(x),"=d"(y):"c"(0));avx=avx&&(((static_cast<unsigned long long>(y)<<32)|x)&6)==6;}if(avx&&(c&(1u<<12)))mask|=NQ_COMPUTE_FMA;if(avx&&(c&(1u<<29)))mask|=NQ_COMPUTE_F16C;if(avx&&__get_cpuid_count(7,0,&a,&b,&c,&d)){if(b&(1u<<5))mask|=NQ_COMPUTE_AVX2;if((b&(1u<<16))&&((static_cast<unsigned long long>(y)<<32|x)&0xe6)==0xe6)mask|=NQ_COMPUTE_AVX512F;}}
#elif defined(__aarch64__) || defined(__arm__)
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    mask|=NQ_COMPUTE_NEON;
#endif
#if defined(__ARM_FEATURE_SVE)
    mask|=NQ_COMPUTE_SVE;
#endif
#endif
    return mask;
}
extern "C" void *nq_compute_aligned_alloc(size_t alignment,size_t bytes){
    if(!alignment||alignment&(alignment-1)||!bytes)return nullptr;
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
extern "C" int nq_compute_parallel_for(size_t begin,size_t end,size_t grain,nq_compute_parallel_fn fn,void *ctx){
    if(!fn||end<begin||!grain)return -1;const size_t count=end-begin;
    const size_t chunks=count/grain+(count%grain?1:0);
    const size_t workers=std::min<std::size_t>(std::max(1u,std::thread::hardware_concurrency()),chunks);
    if(workers<=1){fn(begin,end,ctx);return 0;}
    std::atomic<size_t> next{begin};std::vector<std::thread> threads;
    try { for(size_t w=0;w<workers;++w)threads.emplace_back([&]{for(;;){const size_t b=next.fetch_add(grain);if(b>=end)break;const size_t remaining=end-b;fn(b,b+std::min(grain,remaining),ctx);}}); }
    catch(...) { for(auto& t:threads)if(t.joinable())t.join();return -2; }
    for(auto& t:threads)t.join();return 0;
}
extern "C" nq_compute_event *nq_compute_event_create(void){return new(std::nothrow)nq_compute_event{};}
extern "C" void nq_compute_event_signal(nq_compute_event *event){if(!event)return;{std::lock_guard<std::mutex> lock(event->mutex);event->signaled=true;}event->condition.notify_all();}
extern "C" int nq_compute_event_wait(nq_compute_event *event,uint64_t timeout_ns){
    if(!event)return -1;std::unique_lock<std::mutex> lock(event->mutex);
    if(timeout_ns==UINT64_MAX){event->condition.wait(lock,[&]{return event->signaled;});return 0;}
    return event->condition.wait_for(lock,std::chrono::nanoseconds(timeout_ns),[&]{return event->signaled;})?0:1;
}
extern "C" void nq_compute_event_destroy(nq_compute_event *event){delete event;}
extern "C" uint64_t nq_compute_monotonic_ns(void){const auto now=std::chrono::steady_clock::now().time_since_epoch();return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());}
