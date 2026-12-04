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
#include "noqeri/compute_features.hpp"
extern "C" nq_compute_feature_mask nq_compute_cpu_features(void){return noe::compute::detail::cpuFeatures();}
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
    if(!fn||end<begin||!grain)return -1;
    const size_t count=end-begin;
    const size_t chunks=count/grain+(count%grain?1:0);
    if(!chunks)return 0;
    const size_t workers=std::min<std::size_t>(std::max(1u,std::thread::hardware_concurrency()),chunks);
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    auto work=[&]{
        try{
            while(!failed.load()){
                size_t index=next.load();
                do{if(index>=chunks)return;}while(!next.compare_exchange_weak(index,index+1));
                const size_t b=begin+index*grain;
                fn(b,b+std::min(grain,end-b),ctx);
            }
        }catch(...){failed.store(true);}
    };
    std::vector<std::thread> threads;
    try{for(size_t w=1;w<workers;++w)threads.emplace_back(work);}
    catch(...){failed.store(true);for(auto& t:threads)t.join();return -2;}
    work();
    for(auto& t:threads)t.join();
    return failed.load()?-2:0;
}
extern "C" nq_compute_event *nq_compute_event_create(void){return new(std::nothrow)nq_compute_event{};}
extern "C" void nq_compute_event_signal(nq_compute_event *event){if(!event)return;{std::lock_guard<std::mutex> lock(event->mutex);event->signaled=true;}event->condition.notify_all();}
extern "C" int nq_compute_event_wait(nq_compute_event *event,uint64_t timeout_ns){
    if(!event)return -1;std::unique_lock<std::mutex> lock(event->mutex);
    if(timeout_ns==UINT64_MAX){event->condition.wait(lock,[&]{return event->signaled;});return 0;}
    return event->condition.wait_for(lock,std::chrono::nanoseconds(static_cast<std::chrono::nanoseconds::rep>(std::min<std::uint64_t>(timeout_ns, static_cast<std::uint64_t>(std::chrono::nanoseconds::max().count())))),[&]{return event->signaled;})?0:1;
}
extern "C" void nq_compute_event_destroy(nq_compute_event *event){delete event;}
extern "C" uint64_t nq_compute_monotonic_ns(void){const auto now=std::chrono::steady_clock::now().time_since_epoch();return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());}
