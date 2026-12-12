#include "noqeri/async_runtime.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

struct nq_async_cancel {
  std::atomic<unsigned> refs{1};
  std::atomic<bool> requested{false};
  mutable std::mutex mu;
  std::condition_variable cv;
};

struct async_task {
  nq_async_task_fn fn{};
  void *context{};
  nq_async_cancel *cancel{};
};

struct nq_async_runtime {
  mutable std::mutex mu;
  std::condition_variable cv;
  std::deque<async_task> queue;
  std::vector<std::thread> workers;
  size_t limit{};
  bool stopping=false;
  bool cancelQueued=false;
  size_t running=0;
};

extern "C" {
nq_async_cancel *nq_async_cancel_create(void) { return new (std::nothrow) nq_async_cancel; }
void nq_async_cancel_retain(nq_async_cancel *token) { if (token) token->refs.fetch_add(1, std::memory_order_relaxed); }
void nq_async_cancel_release(nq_async_cancel *token) {
  if (token && token->refs.fetch_sub(1, std::memory_order_acq_rel)==1) delete token;
}
void nq_async_cancel_request(nq_async_cancel *token) {
  if (!token) return;
  token->requested.store(true, std::memory_order_release);
  token->cv.notify_all();
}
int nq_async_cancelled(const nq_async_cancel *token) { return token && token->requested.load(std::memory_order_acquire) ? 1 : 0; }
int nq_async_cancel_wait(nq_async_cancel *token, uint32_t timeout_ms) {
  if (!token) return -22;
  std::unique_lock<std::mutex> lock(token->mu);
  if (token->requested.load(std::memory_order_acquire)) return 1;
  if (timeout_ms==0) return 0;
  if (token->cv.wait_for(lock,std::chrono::milliseconds(timeout_ms),[&]{return token->requested.load(std::memory_order_acquire);})) return 1;
  return 0;
}

nq_async_runtime *nq_async_runtime_create(size_t workers, size_t queue_limit) {
  if (!workers || workers>256 || !queue_limit) return nullptr;
  auto *runtime=new (std::nothrow) nq_async_runtime;
  if (!runtime) return nullptr;
  runtime->limit=queue_limit;
  try {
    for(size_t i=0;i<workers;++i) runtime->workers.emplace_back([runtime]{
      for(;;) {
        async_task task;
        {
          std::unique_lock<std::mutex> lock(runtime->mu);
          runtime->cv.wait(lock,[&]{return runtime->stopping||!runtime->queue.empty();});
          if(runtime->queue.empty()&&runtime->stopping) return;
          if(runtime->queue.empty()) continue;
          task=runtime->queue.front(); runtime->queue.pop_front(); ++runtime->running;
        }
        if(!task.cancel||!nq_async_cancelled(task.cancel)) {
          try { task.fn(task.context,task.cancel); } catch (...) { /* C ABI callback must not unwind into runtime. */ }
        }
        if(task.cancel) nq_async_cancel_release(task.cancel);
        { std::lock_guard<std::mutex> lock(runtime->mu); --runtime->running; }
        runtime->cv.notify_all();
      }
    });
  } catch (...) {
    { std::lock_guard<std::mutex> lock(runtime->mu); runtime->stopping=true; }
    runtime->cv.notify_all(); for(auto& worker:runtime->workers) if(worker.joinable()) worker.join(); delete runtime; return nullptr;
  }
  return runtime;
}

int nq_async_runtime_submit(nq_async_runtime *runtime,nq_async_task_fn task,void *context,nq_async_cancel *cancel) {
  if(!runtime||!task) return -22;
  std::lock_guard<std::mutex> lock(runtime->mu);
  if(runtime->stopping) return -108; // ESHUTDOWN
  if(runtime->queue.size()>=runtime->limit) return -11; // EAGAIN/backpressure
  if(cancel) nq_async_cancel_retain(cancel);
  runtime->queue.push_back({task,context,cancel}); runtime->cv.notify_one(); return 0;
}
size_t nq_async_runtime_pending(const nq_async_runtime *runtime) {
  if(!runtime) return 0; std::lock_guard<std::mutex> lock(runtime->mu); return runtime->queue.size()+runtime->running;
}
int nq_async_runtime_shutdown(nq_async_runtime *runtime,int graceful) {
  if(!runtime) return -22;
  {
    std::lock_guard<std::mutex> lock(runtime->mu);
    if(runtime->stopping) return 0;
    runtime->stopping=true; runtime->cancelQueued=!graceful;
    if(!graceful) { while(!runtime->queue.empty()) { auto task=runtime->queue.front(); runtime->queue.pop_front(); if(task.cancel) { nq_async_cancel_request(task.cancel); nq_async_cancel_release(task.cancel); } } }
  }
  runtime->cv.notify_all(); for(auto& worker:runtime->workers) if(worker.joinable()) worker.join(); return 0;
}
void nq_async_runtime_destroy(nq_async_runtime *runtime) { if(!runtime) return; nq_async_runtime_shutdown(runtime,1); delete runtime; }
}
