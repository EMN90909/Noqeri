#include "noqeri/async_runtime.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>

static void countTask(void *ctx,nq_async_cancel *cancel) {
  auto *count=static_cast<std::atomic<int>*>(ctx);
  if(!nq_async_cancelled(cancel)) count->fetch_add(1);
}
int main() {
  auto *runtime=nq_async_runtime_create(2,8); assert(runtime);
  auto *token=nq_async_cancel_create(); assert(token);
  std::atomic<int> count{0};
  assert(nq_async_runtime_submit(runtime,countTask,&count,token)==0);
  while(nq_async_runtime_pending(runtime)) std::this_thread::yield();
  assert(count==1);
  nq_async_cancel_request(token);
  assert(nq_async_runtime_submit(runtime,countTask,&count,token)==0);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  assert(count==1);
  assert(nq_async_runtime_shutdown(runtime,1)==0);
  assert(nq_async_runtime_submit(runtime,countTask,&count,nullptr)==-108);
  nq_async_cancel_release(token); nq_async_runtime_destroy(runtime);
}
