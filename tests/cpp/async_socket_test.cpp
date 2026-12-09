#include "noqeri/async_socket.h"
#include <cassert>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>

int main() {
  const int listener = nq_async_socket_listen("127.0.0.1", 0, 16);
  assert(listener >= 0);
  sockaddr_in address{};
  socklen_t address_size = sizeof(address);
  assert(getsockname(listener, reinterpret_cast<sockaddr *>(&address), &address_size) == 0);
  nq_async_reactor *reactor = nq_async_reactor_create();
  assert(reactor != nullptr);
  assert(nq_async_reactor_add(reactor, listener, NQ_ASYNC_READ) == 0);
  const int client = nq_async_socket_connect("127.0.0.1", ntohs(address.sin_port));
  assert(client >= 0);
  nq_async_event events[2]{};
  assert(nq_async_reactor_wait(reactor, events, 2, 1000) > 0);
  assert(nq_async_socket_connect_status(client) == 0);
  const int server = nq_async_socket_accept(listener);
  assert(server >= 0);
  assert(nq_async_reactor_add(reactor, server, NQ_ASYNC_READ) == 0);
  const char payload[] = "noqeri-async-socket";
  assert(nq_async_socket_write(client, payload, sizeof(payload)) > 0);
  char received[sizeof(payload)]{};
  int64_t read = -EAGAIN;
  for (int attempt = 0; attempt < 5 && read < 0; ++attempt) {
    assert(nq_async_reactor_wait(reactor, events, 2, 1000) > 0);
    read = nq_async_socket_read(server, received, sizeof(received));
  }
  assert(read == static_cast<int64_t>(sizeof(payload)));
  assert(std::memcmp(payload, received, sizeof(payload)) == 0);
  assert(nq_async_reactor_remove(reactor, server) == 0);
  assert(nq_async_socket_close(server) == 0);
  assert(nq_async_socket_close(client) == 0);
  assert(nq_async_reactor_remove(reactor, listener) == 0);
  assert(nq_async_socket_close(listener) == 0);
  nq_async_reactor_destroy(reactor);
  return 0;
}
