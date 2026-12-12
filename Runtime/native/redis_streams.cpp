#include "noqeri/redis_streams.h"
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <new>
#include <string>
#include <vector>
#if defined(NOQERI_HAS_OPENSSL)
#include <openssl/ssl.h>
#endif
struct nq_redis_streams {
  int fd{-1};
  uint32_t timeout{};
  size_t max_response{};
#if defined(NOQERI_HAS_OPENSSL)
  SSL_CTX *tls_ctx{};
  SSL *tls_ssl{};
#endif
};
#if defined(NOQERI_HAS_OPENSSL)
struct redis_tls_state { SSL_CTX *ctx{}; SSL *ssl{}; };
#endif
static bool safe(const char *s) { return s && std::strlen(s) <= 4096; }
static int wait_fd(int fd, short events, uint32_t timeout) {
  pollfd p{fd, events, 0}; int result;
  do { result = poll(&p, 1, static_cast<int>(timeout)); } while (result < 0 && errno == EINTR);
  if (result == 0) return -ETIMEDOUT;
  if (result < 0) return -errno;
  if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) return -ECONNRESET;
  return 0;
}
static int write_all(nq_redis_streams *r, const std::string &data) {
  size_t offset = 0;
  while (offset < data.size()) {
    int rc = wait_fd(r->fd, POLLOUT, r->timeout); if (rc) return rc;
    ssize_t n;
#if defined(NOQERI_HAS_OPENSSL)
    if (r->tls_ssl) {
      n = SSL_write(r->tls_ssl, data.data() + offset, static_cast<int>(data.size() - offset));
      if (n <= 0) { const int error = SSL_get_error(r->tls_ssl, static_cast<int>(n)); if (error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE) { const int rc2 = wait_fd(r->fd, error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, r->timeout); if (rc2) return rc2; continue; } return -EPROTO; }
    } else
#endif
    { n = send(r->fd, data.data() + offset, data.size() - offset, MSG_NOSIGNAL); }
    if (n <= 0) return n == 0 ? -EPIPE : -errno;
    offset += static_cast<size_t>(n);
  }
  return 0;
}
static int read_more(nq_redis_streams *r, std::string &data) {
  int rc = wait_fd(r->fd, POLLIN, r->timeout); if (rc) return rc;
  char buffer[8192];
  ssize_t n;
#if defined(NOQERI_HAS_OPENSSL)
  if (r->tls_ssl) {
    n = SSL_read(r->tls_ssl, buffer, sizeof(buffer));
    if (n <= 0) { const int error = SSL_get_error(r->tls_ssl, static_cast<int>(n)); if (error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE) { const int rc2 = wait_fd(r->fd, error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, r->timeout); if (rc2) return rc2; return read_more(r, data); } return -ECONNRESET; }
  } else
#endif
  { n = recv(r->fd, buffer, sizeof(buffer), 0); }
  if (n <= 0) return n == 0 ? -ECONNRESET : -errno;
  if (data.size() + static_cast<size_t>(n) > r->max_response) return -EOVERFLOW;
  data.append(buffer, static_cast<size_t>(n)); return 0;
}
static bool complete(const std::string &data) {
  if (data.empty()) return false;
  if (data[0] == '+' || data[0] == '-' || data[0] == ':' || data[0] == '$') return data.find("\r\n") != std::string::npos;
  return data[0] == '*' && data.find("\r\n") != std::string::npos;
}
static int command(nq_redis_streams *r, const std::vector<std::string> &args, std::string &response) {
  std::string request = "*" + std::to_string(args.size()) + "\r\n";
  for (const auto &arg : args) request += "$" + std::to_string(arg.size()) + "\r\n" + arg + "\r\n";
  int rc = write_all(r, request); if (rc) return rc;
  response.clear();
  for (int i = 0; i < 2048 && !complete(response); ++i) { rc = read_more(r, response); if (rc) return rc; }
  return complete(response) ? 0 : -EPROTO;
}
static bool resp_integer(const std::string &response, std::size_t &cursor, std::int64_t &value) {
  if(cursor>=response.size()||response[cursor++]!=':')return false;
  const auto end=response.find("\r\n",cursor); if(end==std::string::npos)return false;
  try { value=std::stoll(response.substr(cursor,end-cursor)); } catch (...) { return false; }
  cursor=end+2; return true;
}
static bool resp_two_integers(const std::string &response, std::int64_t &first, std::int64_t &second) {
  if(response.rfind("*2\r\n",0)!=0)return false;
  std::size_t cursor=4; return resp_integer(response,cursor,first)&&resp_integer(response,cursor,second);
}
static int connect_socket(const char *host, uint16_t port, uint32_t timeout) {
  addrinfo hints{}; hints.ai_socktype = SOCK_STREAM; hints.ai_family = AF_UNSPEC;
  addrinfo *list = nullptr; const std::string service = std::to_string(port);
  if (getaddrinfo(host, service.c_str(), &hints, &list) != 0) return -EHOSTUNREACH;
  int fd = -1;
  for (addrinfo *it = list; it; it = it->ai_next) {
    fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol); if (fd < 0) continue;
    const int flags = fcntl(fd, F_GETFL, 0); if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { close(fd); fd = -1; continue; }
    if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
    if (errno == EINPROGRESS && wait_fd(fd, POLLOUT, timeout) == 0) { int error = 0; socklen_t length = sizeof(error); if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error == 0) break; }
    close(fd); fd = -1;
  }
  freeaddrinfo(list); return fd < 0 ? -ECONNREFUSED : fd;
}
extern "C" {
nq_redis_streams *nq_redis_streams_connect(const char *host, uint16_t port, uint32_t timeout, size_t max_response) {
  if (!safe(host) || !port || !timeout || max_response < 1024 || max_response > 16 * 1024 * 1024) return nullptr;
  const int fd = connect_socket(host, port, timeout); if (fd < 0) return nullptr;
  auto *r = new (std::nothrow) nq_redis_streams{fd, timeout, max_response};
  if (!r) close(fd);
  return r;
}
nq_redis_streams *nq_redis_streams_connect_tls(const char *host, uint16_t port, const char *ca_file,
                                               const char *server_name, uint32_t timeout, size_t max_response) {
#if defined(NOQERI_HAS_OPENSSL)
  if (!safe(ca_file) || !safe(server_name)) return nullptr;
  nq_redis_streams *r = nq_redis_streams_connect(host, port, timeout, max_response);
  if (!r) return nullptr;
  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  if (!ctx || SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) != 1 || SSL_CTX_load_verify_locations(ctx, ca_file, nullptr) != 1) { if (ctx) SSL_CTX_free(ctx); nq_redis_streams_close(r); return nullptr; }
  SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
  SSL *ssl = SSL_new(ctx);
  if (!ssl || SSL_set_fd(ssl, r->fd) != 1 || SSL_set1_host(ssl, server_name) != 1 || SSL_set_tlsext_host_name(ssl, server_name) != 1) { if (ssl) SSL_free(ssl); SSL_CTX_free(ctx); nq_redis_streams_close(r); return nullptr; }
  SSL_set_connect_state(ssl);
  for (;;) {
    const int result = SSL_connect(ssl);
    if (result == 1) break;
    const int error = SSL_get_error(ssl, result);
    if (error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE) { SSL_free(ssl); SSL_CTX_free(ctx); nq_redis_streams_close(r); return nullptr; }
    if (wait_fd(r->fd, error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, timeout) != 0) { SSL_free(ssl); SSL_CTX_free(ctx); nq_redis_streams_close(r); return nullptr; }
  }
  r->tls_ctx = ctx; r->tls_ssl = ssl; return r;
#else
  (void)host; (void)port; (void)ca_file; (void)server_name; (void)timeout; (void)max_response; return nullptr;
#endif
}
int nq_redis_streams_group_create(nq_redis_streams *r, const char *stream, const char *group, const char *start, int mkstream) {
  if (!r || !safe(stream) || !safe(group) || !safe(start)) return -EINVAL;
  std::vector<std::string> args{"XGROUP", "CREATE", stream, group, start}; if (mkstream) args.emplace_back("MKSTREAM");
  std::string response; const int rc = command(r, args, response); return rc ? rc : (response[0] == '-' && response.find("BUSYGROUP") == std::string::npos ? -EPROTO : 0);
}
int nq_redis_streams_add(nq_redis_streams *r, const char *stream, const char *const *keys, const char *const *values, size_t count, char **message_id) {
  if (!r || !safe(stream) || !keys || !values || !count || count > 128 || !message_id) return -EINVAL;
  std::vector<std::string> args{"XADD", stream, "*"}; for (size_t i = 0; i < count; ++i) { if (!safe(keys[i]) || !safe(values[i])) return -EINVAL; args.emplace_back(keys[i]); args.emplace_back(values[i]); }
  std::string response; const int rc = command(r, args, response); if (rc) return rc;
  if (response.empty() || response[0] != '$') return -EPROTO;
  const size_t begin = response.find("\r\n") + 2;
  const size_t end = response.find("\r\n", begin);
  if (end == std::string::npos) return -EPROTO;
  *message_id = static_cast<char *>(std::malloc(end - begin + 1)); if (!*message_id) return -ENOMEM; std::memcpy(*message_id, response.data() + begin, end - begin); (*message_id)[end - begin] = 0; return 0;
}
int nq_redis_streams_read_group(nq_redis_streams *r, const char *group, const char *consumer, const char *stream, const char *id, size_t count, uint32_t block, char **response, size_t *size) {
  if (!r || !safe(group) || !safe(consumer) || !safe(stream) || !safe(id) || !count || count > 10000 || !response || !size) return -EINVAL;
  std::vector<std::string> args{"XREADGROUP", "GROUP", group, consumer, "COUNT", std::to_string(count)}; if (block) { args.emplace_back("BLOCK"); args.emplace_back(std::to_string(block)); } args.insert(args.end(), {"STREAMS", stream, id});
  std::string value; const int rc = command(r, args, value); if (rc) return rc; *response = static_cast<char *>(std::malloc(value.size() + 1)); if (!*response) return -ENOMEM; std::memcpy(*response, value.data(), value.size()); (*response)[value.size()] = 0; *size = value.size(); return 0;
}
int nq_redis_streams_ack(nq_redis_streams *r, const char *stream, const char *group, const char *const *ids, size_t count) {
  if (!r || !safe(stream) || !safe(group) || !ids || !count || count > 10000) return -EINVAL;
  std::vector<std::string> args{"XACK", stream, group};
  for (size_t i = 0; i < count; ++i) { if (!safe(ids[i])) return -EINVAL; args.emplace_back(ids[i]); }
  std::string response;
  return command(r, args, response);
}
int nq_redis_rate_limit_allow(nq_redis_streams *r, const char *key,
                              uint64_t limit, uint64_t window_ms,
                              uint64_t *remaining, uint64_t *retry_after_ms) {
  if(!r||!safe(key)||!limit||!window_ms||!remaining||!retry_after_ms||window_ms>86400000ULL)return -EINVAL;
  // INCR and PEXPIRE are made atomic by EVAL. The key is namespaced so a
  // caller cannot accidentally collide with application data.
  static const char *script="local n=redis.call('INCR',KEYS[1]); if n==1 then redis.call('PEXPIRE',KEYS[1],ARGV[1]) end; return {n,redis.call('PTTL',KEYS[1])}";
  std::string response; const int rc=command(r,{"EVAL",script,"1",std::string("nq:rl:")+key,std::to_string(window_ms)},response); if(rc)return rc;
  std::int64_t used=0,ttl=0; if(!resp_two_integers(response,used,ttl)||used<0||ttl<0)return -EPROTO;
  *remaining=used>=static_cast<std::int64_t>(limit)?0:limit-static_cast<uint64_t>(used);
  *retry_after_ms=static_cast<uint64_t>(ttl); return used<=static_cast<std::int64_t>(limit)?1:0;
}
void nq_redis_free(char *value) { std::free(value); }
void nq_redis_streams_close(nq_redis_streams *r) { if (r) {
#if defined(NOQERI_HAS_OPENSSL)
  if (r->tls_ssl) SSL_free(r->tls_ssl);
  if (r->tls_ctx) SSL_CTX_free(r->tls_ctx);
#endif
  if (r->fd >= 0) close(r->fd);
  delete r;
} }
}
