#include "tcp_host.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <thread>
#if !defined(_WIN32)
#include <netinet/in.h>
#endif
int main() {
#if !defined(_WIN32)
    namespace tcp = noe::tcp_host;
    assert(tcp::listen("", 0, 2) < 0);
    assert(tcp::listen("not-an-ip", 0, 2) < 0);
    assert(tcp::listen("127.0.0.1", 65536, 2) < 0);
    assert(tcp::read(9999999, nullptr, 1) < 0);
    auto listener = tcp::listen("127.0.0.1", 0, 4);
    assert(listener > 0);
    sockaddr_in addr{}; socklen_t size = sizeof(addr);
    auto s = tcp::registry().get(listener);
    assert(::getsockname(s->fd, reinterpret_cast<sockaddr*>(&addr), &size) == 0);
    const auto port = ntohs(addr.sin_port);
    std::thread server([&] {
        auto client = tcp::accept(listener);
        assert(client > 0);
        char request[5]{}; std::int64_t off = 0;
        while (off < 4) { auto n = tcp::read(client, request + off, 4 - off); assert(n > 0); off += n; }
        assert(std::memcmp(request, "ping", 4) == 0);
        off = 0;
        while (off < 4) { auto n = tcp::write(client, "pong" + off, 4 - off); assert(n > 0); off += n; }
        assert(tcp::shutdown(client, 1) == 0);
        tcp::close(client);
        assert(tcp::read(client, request, 1) < 0);
    });
    auto client = tcp::connect("127.0.0.1", port, 2000);
    assert(client > 0);
    assert(tcp::accept(client) < 0);
    assert(tcp::read(client, nullptr, 1) < 0);
    assert(tcp::write(client, "x", -1) < 0);
    std::int64_t off = 0;
    while (off < 4) { auto n = tcp::write(client, "ping" + off, 4 - off); assert(n > 0); off += n; }
    char response[5]{}; off = 0;
    while (off < 4) { auto n = tcp::read(client, response + off, 4 - off); assert(n > 0); off += n; }
    assert(std::memcmp(response, "pong", 4) == 0);
    assert(tcp::read(client, response, 1) == 0);
    tcp::close(client); tcp::close(client);
    server.join();
    tcp::close(listener);
    assert(tcp::accept(listener) < 0);
    assert(tcp::connect("127.0.0.1", port, 0) < 0);
    std::cout << "POSIX TCP host loopback and invalid-handle checks passed\n";
#else
    assert(noe::tcp_host::listen("127.0.0.1", 12345, 1) < 0);
#endif
}
