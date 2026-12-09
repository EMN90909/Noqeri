#ifndef NOQERI_TLS_CLIENT_H
#define NOQERI_TLS_CLIENT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct nq_tls_client nq_tls_client;
nq_tls_client *nq_tls_client_create(const char *ca_file, const char *server_name);
int nq_tls_client_attach(nq_tls_client *, int fd);
int nq_tls_client_handshake(nq_tls_client *);
int64_t nq_tls_client_read(nq_tls_client *, void *, size_t);
int64_t nq_tls_client_write(nq_tls_client *, const void *, size_t);
int nq_tls_client_want_events(nq_tls_client *);
int nq_tls_client_close(nq_tls_client *);
void nq_tls_client_destroy(nq_tls_client *);
#ifdef __cplusplus
}
#endif
#endif
