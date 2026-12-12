#ifndef NOQERI_REDIS_STREAMS_H
#define NOQERI_REDIS_STREAMS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct nq_redis_streams nq_redis_streams;
typedef struct nq_redis_pool nq_redis_pool;
nq_redis_streams *nq_redis_streams_connect(const char *host, uint16_t port,
                                           uint32_t timeout_ms, size_t max_response);
nq_redis_streams *nq_redis_streams_connect_auth(const char *host, uint16_t port,
                                                const char *username,
                                                const char *password,
                                                uint32_t timeout_ms,
                                                size_t max_response);
nq_redis_streams *nq_redis_streams_connect_tls(const char *host, uint16_t port,
                                               const char *ca_file,
                                               const char *server_name,
                                               uint32_t timeout_ms,
                                               size_t max_response);
int nq_redis_streams_group_create(nq_redis_streams *, const char *stream,
                                  const char *group, const char *start_id, int mkstream);
int nq_redis_streams_add(nq_redis_streams *, const char *stream,
                         const char *const *keys, const char *const *values,
                         size_t count, char **message_id);
int nq_redis_streams_read_group(nq_redis_streams *, const char *group,
                                const char *consumer, const char *stream,
                                const char *id, size_t count, uint32_t block_ms,
                                char **response, size_t *response_size);
int nq_redis_streams_ack(nq_redis_streams *, const char *stream,
                         const char *group, const char *const *ids, size_t count);
/* Atomic distributed fixed-window admission. The counter and expiry are
 * committed by Redis itself, so all Noqeri workers share one limit. Returns
 * 1 when admitted, 0 when rejected, or a negative errno-style failure. */
int nq_redis_rate_limit_allow(nq_redis_streams *, const char *key,
                              uint64_t limit, uint64_t window_ms,
                              uint64_t *remaining, uint64_t *retry_after_ms);
nq_redis_pool *nq_redis_pool_create(const char *host, uint16_t port,
                                    const char *username, const char *password,
                                    size_t capacity, uint32_t timeout_ms,
                                    size_t max_response);
nq_redis_streams *nq_redis_pool_acquire(nq_redis_pool *, uint32_t timeout_ms);
int nq_redis_pool_release(nq_redis_pool *, nq_redis_streams *);
void nq_redis_pool_destroy(nq_redis_pool *);
void nq_redis_free(char *value);
void nq_redis_streams_close(nq_redis_streams *);
#ifdef __cplusplus
}
#endif
#endif
