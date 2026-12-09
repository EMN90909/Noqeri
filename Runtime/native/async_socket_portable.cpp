#include "noqeri/async_socket.h"
#include <cerrno>
#include <cstring>
#include <new>
#include <vector>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "Ws2_32.lib")
using pollfd = WSAPOLLFD;
using socket_length_t = int;
static int socket_error() { return WSAGetLastError(); }
static int close_fd(int fd) { return closesocket(static_cast<SOCKET>(fd)) == 0 ? 0 : -socket_error(); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr int WSAEWOULDBLOCK = EWOULDBLOCK;
using socket_length_t = socklen_t;
static int socket_error() { return errno; }
static int close_fd(int fd) { return close(fd) == 0 ? 0 : -errno; }
#endif
struct watcher { int fd; uint32_t events; };
struct nq_async_reactor { std::vector<watcher> watchers; };
static short to_poll(uint32_t events) { short result = 0; if (events & NQ_ASYNC_READ) result |= POLLIN; if (events & NQ_ASYNC_WRITE) result |= POLLOUT; return result; }
extern "C" {
nq_async_reactor *nq_async_reactor_create(void) {
#if defined(_WIN32)
  WSADATA data{}; if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return nullptr;
#endif
  return new (std::nothrow) nq_async_reactor{};
}
static int find_fd(nq_async_reactor *r, int fd) { for (size_t i = 0; i < r->watchers.size(); ++i) if (r->watchers[i].fd == fd) return static_cast<int>(i); return -1; }
int nq_async_reactor_add(nq_async_reactor *r, int fd, uint32_t events) { if (!r || fd < 0 || !events || (events & ~(NQ_ASYNC_READ | NQ_ASYNC_WRITE)) || find_fd(r, fd) >= 0) return -EINVAL; r->watchers.push_back({fd, events}); return 0; }
int nq_async_reactor_modify(nq_async_reactor *r, int fd, uint32_t events) { if (!r || !events || (events & ~(NQ_ASYNC_READ | NQ_ASYNC_WRITE))) return -EINVAL; const int i = find_fd(r, fd); if (i < 0) return -ENOENT; r->watchers[static_cast<size_t>(i)].events = events; return 0; }
int nq_async_reactor_remove(nq_async_reactor *r, int fd) { if (!r) return -EINVAL; const int i = find_fd(r, fd); if (i < 0) return -ENOENT; r->watchers.erase(r->watchers.begin() + i); return 0; }
int nq_async_reactor_wait(nq_async_reactor *r, nq_async_event *out, int capacity, int timeout_ms) {
  if (!r || !out || capacity <= 0 || timeout_ms < -1 || r->watchers.size() > 65536) return -EINVAL;
  std::vector<pollfd> pollers; pollers.reserve(r->watchers.size()); for (const auto &w : r->watchers) pollers.push_back({w.fd, to_poll(w.events), 0});
#if defined(_WIN32)
  const int count = WSAPoll(pollers.data(), static_cast<ULONG>(pollers.size()), timeout_ms);
#else
  int count; do { count = poll(pollers.data(), pollers.size(), timeout_ms); } while (count < 0 && errno == EINTR);
#endif
  if (count < 0) return -socket_error();
  int written = 0;
  for (size_t i = 0; i < pollers.size() && written < capacity; ++i) if (pollers[i].revents) { out[written].fd = pollers[i].fd; out[written].events = 0; if (pollers[i].revents & POLLIN) out[written].events |= NQ_ASYNC_READ; if (pollers[i].revents & POLLOUT) out[written].events |= NQ_ASYNC_WRITE; if (pollers[i].revents & (POLLERR | POLLHUP | POLLNVAL)) out[written].events |= NQ_ASYNC_ERROR; ++written; }
  return written;
}
void nq_async_reactor_destroy(nq_async_reactor *r) { delete r; }
int nq_async_socket_set_nonblocking(int fd) {
#if defined(_WIN32)
  u_long mode = 1; return ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &mode) == 0 ? 0 : -socket_error();
#else
  const int flags = fcntl(fd, F_GETFL); if (flags < 0) return -errno; return fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ? -errno : 0;
#endif
}
static int make_socket() {
  const int fd = static_cast<int>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)); if (fd < 0) return -socket_error();
  const int rc = nq_async_socket_set_nonblocking(fd); if (rc) { close_fd(fd); return rc; } return fd;
}
static bool address(const char *host, uint16_t port, sockaddr_in *result) { if (!host || !result) return false; std::memset(result, 0, sizeof(*result)); result->sin_family = AF_INET; result->sin_port = htons(port); return inet_pton(AF_INET, host, &result->sin_addr) == 1; }
int nq_async_socket_listen(const char *host, uint16_t port, int backlog) { sockaddr_in addr{}; if (backlog <= 0 || !address(host, port, &addr)) return -EINVAL; const int fd = make_socket(); if (fd < 0) return fd; int reuse = 1; setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&reuse), sizeof(reuse)); if (bind(static_cast<SOCKET>(fd), reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0 || listen(static_cast<SOCKET>(fd), backlog) < 0) { const int e = socket_error(); close_fd(fd); return -e; } return fd; }
int nq_async_socket_accept(int listener) { sockaddr_in addr{}; socket_length_t size = sizeof(addr); const int fd = static_cast<int>(accept(static_cast<SOCKET>(listener), reinterpret_cast<sockaddr *>(&addr), &size)); if (fd < 0) return -socket_error(); const int rc = nq_async_socket_set_nonblocking(fd); if (rc) { close_fd(fd); return rc; } return fd; }
int nq_async_socket_connect(const char *host, uint16_t port) { sockaddr_in addr{}; if (!address(host, port, &addr)) return -EINVAL; const int fd = make_socket(); if (fd < 0) return fd; if (connect(static_cast<SOCKET>(fd), reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) { const int e = socket_error(); if (e != EINPROGRESS && e != WSAEWOULDBLOCK) { close_fd(fd); return -e; } } return fd; }
int nq_async_socket_connect_status(int fd) { int error = 0; socket_length_t size = sizeof(error); if (getsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &size) < 0) return -socket_error(); return error == 0 ? 0 : -error; }
int64_t nq_async_socket_read(int fd, void *buffer, size_t size) { if (fd < 0 || (!buffer && size)) return -EINVAL; if (!size) return 0; const int n = recv(static_cast<SOCKET>(fd), static_cast<char *>(buffer), static_cast<int>(size), 0); return n < 0 ? -socket_error() : n; }
int64_t nq_async_socket_write(int fd, const void *buffer, size_t size) { if (fd < 0 || (!buffer && size)) return -EINVAL; if (!size) return 0; const int n = send(static_cast<SOCKET>(fd), static_cast<const char *>(buffer), static_cast<int>(size), 0); return n < 0 ? -socket_error() : n; }
int nq_async_socket_close(int fd) { return fd < 0 ? -EINVAL : close_fd(fd); }
}
