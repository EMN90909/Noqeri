#ifndef NOQERI_ASYNC_SOCKET_H
#define NOQERI_ASYNC_SOCKET_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct nq_async_reactor nq_async_reactor;
typedef struct { int fd; uint32_t events; } nq_async_event;
enum { NQ_ASYNC_READ = 1u, NQ_ASYNC_WRITE = 2u, NQ_ASYNC_ERROR = 4u };
nq_async_reactor *nq_async_reactor_create(void);
int nq_async_reactor_add(nq_async_reactor *, int, uint32_t);
int nq_async_reactor_modify(nq_async_reactor *, int, uint32_t);
int nq_async_reactor_remove(nq_async_reactor *, int);
int nq_async_reactor_wait(nq_async_reactor *, nq_async_event *, int, int);
void nq_async_reactor_destroy(nq_async_reactor *);
int nq_async_socket_set_nonblocking(int);
int nq_async_socket_listen(const char *, uint16_t, int);
int nq_async_socket_accept(int);
int nq_async_socket_connect(const char *, uint16_t);
int nq_async_socket_connect_status(int);
int64_t nq_async_socket_read(int, void *, size_t);
int64_t nq_async_socket_write(int, const void *, size_t);
int nq_async_socket_close(int);
#ifdef __cplusplus
}
#endif
#endif
