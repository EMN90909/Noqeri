#ifndef NOQERI_POSTGREST_H
#define NOQERI_POSTGREST_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct nq_postgrest nq_postgrest;
typedef struct { int status; const char *body; size_t body_size; } nq_postgrest_response;
nq_postgrest *nq_postgrest_create(const char *base_url, const char *bearer_token,
                                  uint32_t timeout_ms, size_t max_body);
int nq_postgrest_request(nq_postgrest *, const char *method, const char *path,
                         const char *json_body, nq_postgrest_response *out);
void nq_postgrest_response_free(nq_postgrest_response *);
void nq_postgrest_destroy(nq_postgrest *);
#ifdef __cplusplus
}
#endif
#endif
