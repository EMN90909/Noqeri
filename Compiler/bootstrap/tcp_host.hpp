#pragma once
// Socket handles are runtime-owned and distinct from file descriptors.
// POSIX host implementation; unsupported targets fail closed.
#include <cstdint>
#include <cstddef>
#include <string>
#if !defined(_WIN32)
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <unordered_map>
#endif

namespace noe::tcp_host {
#if !defined(_WIN32)
struct Socket {
    explicit Socket(int value, bool listening) : fd(value), listener(listening) {}
    ~Socket() { if (fd >= 0) ::close(fd); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    int fd;
    bool listener;
};
class Registry {
public:
    std::int64_t add(int fd, bool listener) {
        auto s = std::make_shared<Socket>(fd, listener);
        std::lock_guard<std::mutex> guard(mutex_);
        if (sockets_.size() >= 1024 || next_ == INT64_MAX) return -1;
        const auto key = next_++;
        sockets_.emplace(key, std::move(s));
        return key;
    }
    std::shared_ptr<Socket> get(std::int64_t key) {
        std::lock_guard<std::mutex> guard(mutex_);
        auto it = sockets_.find(key);
        return it == sockets_.end() ? nullptr : it->second;
    }
    void close(std::int64_t key) {
        std::shared_ptr<Socket> s;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            auto it = sockets_.find(key);
            if (it == sockets_.end()) return;
            s = std::move(it->second);
            sockets_.erase(it);
        }
        ::shutdown(s->fd, SHUT_RDWR);
    }
private:
    std::mutex mutex_;
    std::unordered_map<std::int64_t, std::shared_ptr<Socket>> sockets_;
    std::int64_t next_ = 1;
};
inline Registry& registry() { static Registry instance; return instance; }
inline bool configure(int fd, bool listener) {
    if (::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) return false;
    if (!listener) {
        timeval timeout{30, 0};
        if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0 ||
            ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) < 0) return false;
#ifdef SO_NOSIGPIPE
        int yes = 1;
        if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes)) < 0) return false;
#endif
    }
    return true;
}
inline bool validAddress(const std::string& address) {
    return !address.empty() && address.size() <= 253 && address.find('\0') == std::string::npos;
}
inline std::int64_t listen(const std::string& address, std::int64_t port, std::int64_t backlog) {
    if (!validAddress(address) || port < 0 || port > 65535 || backlog < 1 || backlog > 4096) return -1;
    addrinfo hints{}; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM; hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    addrinfo* list = nullptr;
    const auto service = std::to_string(port);
    if (::getaddrinfo(address.c_str(), service.c_str(), &hints, &list) != 0) return -1;
    std::int64_t handle = -1;
    for (auto* a = list; a; a = a->ai_next) {
        int fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        int yes = 1;
        if (configure(fd, true) && ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == 0 &&
            ::bind(fd, a->ai_addr, a->ai_addrlen) == 0 && ::listen(fd, static_cast<int>(backlog)) == 0) {
            handle = registry().add(fd, true);
            break;
        }
        ::close(fd);
    }
    ::freeaddrinfo(list);
    return handle;
}
inline std::int64_t connect(const std::string& host, std::int64_t port, std::int64_t timeoutMs) {
    if (!validAddress(host) || port < 1 || port > 65535 || timeoutMs < 0 || timeoutMs > 300000) return -1;
    addrinfo hints{}; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM; hints.ai_flags = AI_NUMERICSERV;
    addrinfo* list = nullptr;
    const auto service = std::to_string(port);
    if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &list) != 0) return -1;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::int64_t handle = -1;
    for (auto* a = list; a; a = a->ai_next) {
        int fd = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags < 0 || !configure(fd, false) || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { ::close(fd); continue; }
        bool ok = ::connect(fd, a->ai_addr, a->ai_addrlen) == 0;
        if (!ok && (errno == EINPROGRESS || errno == EINTR)) {
            pollfd event{fd, POLLOUT, 0};
            int ready;
            do {
                auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
                ready = ::poll(&event, 1, static_cast<int>(std::max<std::int64_t>(0, remaining)));
            } while (ready < 0 && errno == EINTR && std::chrono::steady_clock::now() < deadline);
            int status = 0; socklen_t size = sizeof(status);
            ok = ready > 0 && ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &status, &size) == 0 && status == 0;
        }
        if (ok && ::fcntl(fd, F_SETFL, flags) == 0) { handle = registry().add(fd, false); break; }
        ::close(fd);
        if (std::chrono::steady_clock::now() >= deadline) break;
    }
    ::freeaddrinfo(list);
    return handle;
}
inline std::int64_t accept(std::int64_t handle) {
    auto s = registry().get(handle);
    if (!s || !s->listener) return -1;
    int fd;
    do { fd = ::accept(s->fd, nullptr, nullptr); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return -1;
    if (!configure(fd, false)) { ::close(fd); return -1; }
    return registry().add(fd, false);
}
inline std::int64_t read(std::int64_t handle, void* data, std::int64_t count) {
    auto s = registry().get(handle);
    if (!s || s->listener || count < 0 || count > INT_MAX || (!data && count)) return -1;
    if (count == 0) return 0;
    ssize_t n;
    do { n = ::recv(s->fd, data, static_cast<std::size_t>(count), 0); } while (n < 0 && errno == EINTR);
    return n < 0 ? -1 : n;
}
inline std::int64_t write(std::int64_t handle, const void* data, std::int64_t count) {
    auto s = registry().get(handle);
    if (!s || s->listener || count < 0 || count > INT_MAX || (!data && count)) return -1;
    if (count == 0) return 0;
    ssize_t n;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags = MSG_NOSIGNAL;
#endif
    do { n = ::send(s->fd, data, static_cast<std::size_t>(count), flags); } while (n < 0 && errno == EINTR);
    return n < 0 ? -1 : n;
}
inline std::int64_t shutdown(std::int64_t handle, std::int64_t direction) {
    auto s = registry().get(handle);
    if (!s || s->listener || direction < 0 || direction > 2) return -1;
    return ::shutdown(s->fd, direction == 0 ? SHUT_RD : direction == 1 ? SHUT_WR : SHUT_RDWR);
}
inline void close(std::int64_t handle) { registry().close(handle); }
#else
inline std::int64_t listen(const std::string&, std::int64_t, std::int64_t) { return -1; }
inline std::int64_t connect(const std::string&, std::int64_t, std::int64_t) { return -1; }
inline std::int64_t accept(std::int64_t) { return -1; }
inline std::int64_t read(std::int64_t, void*, std::int64_t) { return -1; }
inline std::int64_t write(std::int64_t, const void*, std::int64_t) { return -1; }
inline std::int64_t shutdown(std::int64_t, std::int64_t) { return -1; }
inline void close(std::int64_t) {}
#endif
} // namespace noe::tcp_host
