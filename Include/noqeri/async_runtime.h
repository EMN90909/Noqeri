#ifndef NOQERI_ASYNC_RUNTIME_H
#define NOQERI_ASYNC_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nq_async_cancel nq_async_cancel;
typedef struct nq_async_runtime nq_async_runtime;
typedef void (*nq_async_task_fn)(void *context, nq_async_cancel *cancel);

nq_async_cancel *nq_async_cancel_create(void);
void nq_async_cancel_retain(nq_async_cancel *token);
void nq_async_cancel_release(nq_async_cancel *token);
void nq_async_cancel_request(nq_async_cancel *token);
int nq_async_cancelled(const nq_async_cancel *token);
int nq_async_cancel_wait(nq_async_cancel *token, uint32_t timeout_ms);

nq_async_runtime *nq_async_runtime_create(size_t workers, size_t queue_limit);
int nq_async_runtime_submit(nq_async_runtime *runtime, nq_async_task_fn task,
                            void *context, nq_async_cancel *cancel);
size_t nq_async_runtime_pending(const nq_async_runtime *runtime);
// graceful=1 drains accepted work; graceful=0 cancels queued work and stops
// workers after the currently running callback returns.
int nq_async_runtime_shutdown(nq_async_runtime *runtime, int graceful);
void nq_async_runtime_destroy(nq_async_runtime *runtime);

#ifdef __cplusplus
}
#endif
#endif
