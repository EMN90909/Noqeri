#include "noqeri/async_socket.h"
#include <cerrno>
#include <cstring>
#include <new>
#include <vector>
#if defined(__linux__)
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
struct nq_async_reactor { int epfd; };
static uint32_t to_epoll(uint32_t events) {
  uint32_t result = 0;
  if (events & NQ_ASYNC_READ) result |= EPOLLIN;
  if (events & NQ_ASYNC_WRITE) result |= EPOLLOUT;
  return result;
}
extern "C" {
nq_async_reactor *nq_async_reactor_create(void) {
  const int epfd = epoll_create1(EPOLL_CLOEXEC);
  if (epfd < 0) return nullptr;
  auto *reactor = new (std::nothrow) nq_async_reactor{epfd};
  if (!reactor) close(epfd);
  return reactor;
}
static int control(nq_async_reactor *reactor, int operation, int fd, uint32_t events) {
  if (!reactor || fd < 0 || (events & ~(NQ_ASYNC_READ | NQ_ASYNC_WRITE)) ||
      (operation != EPOLL_CTL_DEL && events == 0)) return -EINVAL;
  epoll_event event{};
  event.events = to_epoll(events);
  event.data.fd = fd;
  if (epoll_ctl(reactor->epfd, operation, fd,
                operation == EPOLL_CTL_DEL ? nullptr : &event) < 0) return -errno;
  return 0;
}
int nq_async_reactor_add(nq_async_reactor *r, int fd, uint32_t e) { return control(r, EPOLL_CTL_ADD, fd, e); }
int nq_async_reactor_modify(nq_async_reactor *r, int fd, uint32_t e) { return control(r, EPOLL_CTL_MOD, fd, e); }
int nq_async_reactor_remove(nq_async_reactor *r, int fd) { return control(r, EPOLL_CTL_DEL, fd, 0); }
int nq_async_reactor_wait(nq_async_reactor *r, nq_async_event *out, int capacity, int timeout_ms) {
  if (!r || !out || capacity <= 0 || capacity > 65536 || timeout_ms < -1) return -EINVAL;
  std::vector<epoll_event> events(static_cast<size_t>(capacity));
  int count;
  do { count = epoll_wait(r->epfd, events.data(), capacity, timeout_ms); }
  while (count < 0 && errno == EINTR);
  if (count < 0) return -errno;
  for (int i = 0; i < count; ++i) {
    out[i].fd = events[i].data.fd;
    out[i].events = 0;
    if (events[i].events & EPOLLIN) out[i].events |= NQ_ASYNC_READ;
    if (events[i].events & EPOLLOUT) out[i].events |= NQ_ASYNC_WRITE;
    if (events[i].events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) out[i].events |= NQ_ASYNC_ERROR;
  }
  return count;
}
void nq_async_reactor_destroy(nq_async_reactor *r) { if (r) { close(r->epfd); delete r; } }
int nq_async_socket_set_nonblocking(int fd) {
  const int flags = fcntl(fd, F_GETFL);
  if (flags < 0) return -errno;
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ? -errno : 0;
}
static int make_socket() {
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -errno;
  if (nq_async_socket_set_nonblocking(fd) < 0) { const int e = errno; close(fd); return -e; }
  return fd;
}
static bool address(const char *host, uint16_t port, sockaddr_in *result) {
  if (!host || !result) return false;
  std::memset(result, 0, sizeof(*result));
  result->sin_family = AF_INET;
  result->sin_port = htons(port);
  return inet_pton(AF_INET, host, &result->sin_addr) == 1;
}
int nq_async_socket_listen(const char *host, uint16_t port, int backlog) {
  if (backlog <= 0) return -EINVAL;
  sockaddr_in addr{};
  if (!address(host, port, &addr)) return -EINVAL;
  const int fd = make_socket();
  if (fd < 0) return fd;
  int reuse = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
  if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0 || listen(fd, backlog) < 0) {
    const int e = errno; close(fd); return -e;
  }
  return fd;
}
int nq_async_socket_accept(int listener_fd) {
  const int fd = accept4(listener_fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
  return fd < 0 ? -errno : fd;
}
int nq_async_socket_connect(const char *host, uint16_t port) {
  sockaddr_in addr{};
  if (!address(host, port, &addr)) return -EINVAL;
  const int fd = make_socket();
  if (fd < 0) return fd;
  if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0 && errno != EINPROGRESS) {
    const int e = errno; close(fd); return -e;
  }
  return fd;
}
int nq_async_socket_connect_status(int fd) {
  if (fd < 0) return -EINVAL;
  int error = 0;
  socklen_t size = sizeof(error);
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0) return -errno;
  return error == 0 ? 0 : -error;
}
int64_t nq_async_socket_read(int fd, void *buffer, size_t size) {
  if (fd < 0 || (!buffer && size)) return -EINVAL;
  if (size == 0) return 0;
  const ssize_t result = recv(fd, buffer, size, MSG_DONTWAIT);
  return result < 0 ? -errno : result;
}
int64_t nq_async_socket_write(int fd, const void *buffer, size_t size) {
  if (fd < 0 || (!buffer && size)) return -EINVAL;
  if (size == 0) return 0;
  const ssize_t result = send(fd, buffer, size, MSG_DONTWAIT | MSG_NOSIGNAL);
  return result < 0 ? -errno : result;
}
int nq_async_socket_close(int fd) { if (fd < 0) return -EINVAL; return close(fd) < 0 ? -errno : 0; }
}
#else
struct nq_async_reactor {};
extern "C" {
nq_async_reactor *nq_async_reactor_create(void) { return nullptr; }
int nq_async_reactor_add(nq_async_reactor *, int, uint32_t) { return -ENOSYS; }
int nq_async_reactor_modify(nq_async_reactor *, int, uint32_t) { return -ENOSYS; }
int nq_async_reactor_remove(nq_async_reactor *, int) { return -ENOSYS; }
int nq_async_reactor_wait(nq_async_reactor *, nq_async_event *, int, int) { return -ENOSYS; }
void nq_async_reactor_destroy(nq_async_reactor *) {}
int nq_async_socket_set_nonblocking(int) { return -ENOSYS; }
int nq_async_socket_listen(const char *, uint16_t, int) { return -ENOSYS; }
int nq_async_socket_accept(int) { return -ENOSYS; }
int nq_async_socket_connect(const char *, uint16_t) { return -ENOSYS; }
int nq_async_socket_connect_status(int) { return -ENOSYS; }
int64_t nq_async_socket_read(int, void *, size_t) { return -ENOSYS; }
int64_t nq_async_socket_write(int, const void *, size_t) { return -ENOSYS; }
int nq_async_socket_close(int) { return -ENOSYS; }
}
#endif
