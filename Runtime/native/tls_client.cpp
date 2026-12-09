#include "noqeri/tls_client.h"
#include <cerrno>
#include <new>
#include <cstring>
#if defined(NOQERI_HAS_OPENSSL)
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <unistd.h>
struct nq_tls_client { SSL_CTX *ctx{}; SSL *ssl{}; int fd{-1}; int wanted{}; };
static int result_error(nq_tls_client *c, int result) {
  const int error = SSL_get_error(c->ssl, result);
  if (error == SSL_ERROR_WANT_READ) { c->wanted = 1; return -EAGAIN; }
  if (error == SSL_ERROR_WANT_WRITE) { c->wanted = 2; return -EAGAIN; }
  c->wanted = 0;
  return error == SSL_ERROR_ZERO_RETURN ? -ECONNRESET : -EPROTO;
}
extern "C" {
nq_tls_client *nq_tls_client_create(const char *ca_file, const char *server_name) {
  if (!ca_file || !*ca_file || !server_name || !*server_name) return nullptr;
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  if (!ctx || SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) != 1 ||
      SSL_CTX_load_verify_locations(ctx, ca_file, nullptr) != 1) {
    if (ctx) SSL_CTX_free(ctx);
    return nullptr;
  }
  SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
  SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION);
  auto *client = new (std::nothrow) nq_tls_client{};
  if (!client) { SSL_CTX_free(ctx); return nullptr; }
  client->ctx = ctx;
  client->ssl = SSL_new(ctx);
  if (!client->ssl || SSL_set1_host(client->ssl, server_name) != 1 ||
      SSL_set_tlsext_host_name(client->ssl, server_name) != 1) {
    if (client->ssl) SSL_free(client->ssl);
    SSL_CTX_free(ctx);
    delete client;
    return nullptr;
  }
  return client;
}
int nq_tls_client_attach(nq_tls_client *c, int fd) {
  if (!c || !c->ssl || fd < 0 || c->fd >= 0) return -EINVAL;
  if (SSL_set_fd(c->ssl, fd) != 1) return -EINVAL;
  SSL_set_connect_state(c->ssl); c->fd = fd; return 0;
}
int nq_tls_client_handshake(nq_tls_client *c) {
  if (!c || !c->ssl || c->fd < 0) return -ENOTCONN;
  const int result = SSL_do_handshake(c->ssl);
  if (result == 1) { c->wanted = 0; return 0; }
  return result_error(c, result);
}
int64_t nq_tls_client_read(nq_tls_client *c, void *buffer, size_t size) {
  if (!c || !c->ssl || c->fd < 0 || (!buffer && size)) return -EINVAL;
  if (!size) return 0;
  const int result = SSL_read(c->ssl, buffer, static_cast<int>(size > INT32_MAX ? INT32_MAX : size));
  if (result > 0) { c->wanted = 0; return result; }
  return result_error(c, result);
}
int64_t nq_tls_client_write(nq_tls_client *c, const void *buffer, size_t size) {
  if (!c || !c->ssl || c->fd < 0 || (!buffer && size)) return -EINVAL;
  if (!size) return 0;
  const int result = SSL_write(c->ssl, buffer, static_cast<int>(size > INT32_MAX ? INT32_MAX : size));
  if (result > 0) { c->wanted = 0; return result; }
  return result_error(c, result);
}
int nq_tls_client_want_events(nq_tls_client *c) { return c ? c->wanted : -EINVAL; }
int nq_tls_client_close(nq_tls_client *c) {
  if (!c) return -EINVAL;
  if (c->ssl) { SSL_shutdown(c->ssl); SSL_free(c->ssl); c->ssl = nullptr; }
  if (c->fd >= 0) { const int fd = c->fd; c->fd = -1; return close(fd) < 0 ? -errno : 0; }
  return 0;
}
void nq_tls_client_destroy(nq_tls_client *c) { if (c) { nq_tls_client_close(c); if (c->ctx) SSL_CTX_free(c->ctx); delete c; } }
}
#else
struct nq_tls_client {};
extern "C" {
nq_tls_client *nq_tls_client_create(const char *, const char *) { return nullptr; }
int nq_tls_client_attach(nq_tls_client *, int) { return -ENOSYS; }
int nq_tls_client_handshake(nq_tls_client *) { return -ENOSYS; }
int64_t nq_tls_client_read(nq_tls_client *, void *, size_t) { return -ENOSYS; }
int64_t nq_tls_client_write(nq_tls_client *, const void *, size_t) { return -ENOSYS; }
int nq_tls_client_want_events(nq_tls_client *) { return -ENOSYS; }
int nq_tls_client_close(nq_tls_client *) { return -ENOSYS; }
void nq_tls_client_destroy(nq_tls_client *) {}
}
#endif
