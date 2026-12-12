#pragma once

#include "async_runtime.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace noe::web {

struct RequestLimits {
    std::size_t maxHeaderBytes=32*1024;
    std::size_t maxHeaders=128;
    std::size_t maxBodyBytes=16*1024*1024;
    std::size_t maxQueuedBodyBytes=2*1024*1024;
    std::chrono::milliseconds headerTimeout{4000};
    std::chrono::milliseconds bodyTimeout{30000};
};

struct HttpRequest {
    std::string method;
    std::string target;
    std::string version="HTTP/1.1";
    std::map<std::string,std::string> headers;
    std::map<std::string,std::string> params;
    std::string body;
    bool keepAlive=true;
    bool chunked=false;
};
struct HttpResponse {
    unsigned status=200;
    std::string contentType="text/plain; charset=utf-8";
    std::map<std::string,std::string> headers;
    std::string body;
    bool close=false;
};

class Cancellation {
public:
    void request() noexcept { requested_.store(true,std::memory_order_release); cv_.notify_all(); }
    bool requested() const noexcept { return requested_.load(std::memory_order_acquire); }
    bool waitFor(std::chrono::milliseconds timeout) const;
private:
    std::atomic<bool> requested_{false};
    mutable std::mutex mutex_;
    mutable std::condition_variable cv_;
};

// A bounded body channel. Producers are rejected when the high-water mark is
// reached, which makes upload backpressure explicit instead of allocating an
// unbounded request body while a handler or database is slow.
class BodyStream {
public:
    explicit BodyStream(std::size_t maxBytes=2*1024*1024):maxBytes_(maxBytes){}
    bool push(std::string chunk, Cancellation* cancellation=nullptr);
    std::optional<std::string> read(Cancellation* cancellation=nullptr);
    void close();
    std::size_t queuedBytes() const;
private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::string> chunks_;
    std::size_t queuedBytes_=0, maxBytes_;
    bool closed_=false;
};

struct RouteMatch { std::map<std::string,std::string> params; };
using HttpHandler = std::function<HttpResponse(const HttpRequest&,Cancellation&)>;
using HttpMiddleware = std::function<HttpResponse(const HttpRequest&,Cancellation&,const HttpHandler&)>;

class Router {
public:
    bool add(std::string method,std::string pattern,HttpHandler handler);
    void use(HttpMiddleware middleware);
    std::optional<HttpResponse> dispatch(HttpRequest request,Cancellation& cancellation) const;
    static std::optional<RouteMatch> match(const std::string& pattern,const std::string& path);
private:
    struct Route { std::string method,pattern; HttpHandler handler; };
    std::vector<Route> routes_;
    std::vector<HttpMiddleware> middleware_;
};

class Http1Parser {
public:
    explicit Http1Parser(RequestLimits limits={}):limits_(limits){}
    bool feed(const char* data,std::size_t size);
    bool next(HttpRequest& request);
    bool failed() const noexcept { return failed_; }
    const std::string& error() const noexcept { return error_; }
private:
    bool parseOne(HttpRequest& request);
    RequestLimits limits_;
    std::string buffer_,error_;
    bool failed_=false;
};

struct MultipartPart {
    std::map<std::string,std::string> headers;
    std::string body;
};
using MultipartHeadersCallback=std::function<bool(const std::map<std::string,std::string>&)>;
using MultipartChunkCallback=std::function<bool(const char*,std::size_t)>;
// Incremental multipart consumer. It never constructs the complete request
// body; each part's bytes are delivered as soon as the next boundary is known.
bool streamMultipart(BodyStream& body,const std::string& contentType,
                     std::size_t maxBytes,MultipartHeadersCallback onHeaders,
                     MultipartChunkCallback onChunk,Cancellation* cancellation=nullptr);

// Bounded multipart/form-data decoding for handlers that choose to materialize
// a part. Large uploads should consume BodyStream directly and apply the same
// limits before persisting each part.
std::optional<std::vector<MultipartPart>> parseMultipart(const HttpRequest& request,
                                                          std::size_t maxParts=64);

struct PoolStats { std::size_t idle=0, inUse=0, waiting=0, capacity=0; };

// Adapter-neutral bounded pool. PostgreSQL, SQLite, MongoDB and NoeQLx each
// supply a connection factory/close function while the admission, timeout,
// cancellation and graceful-drain rules remain identical.
template<class Connection>
class AsyncPool {
public:
    using Factory=std::function<std::shared_ptr<Connection>()>;
    explicit AsyncPool(std::size_t capacity,Factory factory):capacity_(capacity),factory_(std::move(factory)){}
    std::shared_ptr<Connection> acquire(Cancellation* cancellation=nullptr,std::chrono::milliseconds timeout=std::chrono::seconds(5)) {
        std::unique_lock<std::mutex> lock(mutex_); ++waiting_;
        const auto deadline=std::chrono::steady_clock::now()+timeout;
        while(!closing_&&idle_.empty()&&inUse_>=capacity_) {
            if(cancellation&&cancellation->requested()) { --waiting_; return {}; }
            if(cv_.wait_until(lock,deadline)==std::cv_status::timeout) { --waiting_; return {}; }
        }
        --waiting_; if(closing_) return {};
        if(!idle_.empty()) { auto result=idle_.front(); idle_.pop_front(); ++inUse_; return result; }
        auto result=factory_?factory_():nullptr; if(result) ++inUse_; return result;
    }
    void release(std::shared_ptr<Connection> connection) { if(!connection)return; std::lock_guard<std::mutex> lock(mutex_); if(inUse_)--inUse_; if(!closing_)idle_.push_back(std::move(connection)); cv_.notify_one(); }
    void close() { std::lock_guard<std::mutex> lock(mutex_); closing_=true; idle_.clear(); cv_.notify_all(); }
    PoolStats stats() const { std::lock_guard<std::mutex> lock(mutex_); return {idle_.size(),inUse_,waiting_,capacity_}; }
private:
    mutable std::mutex mutex_; std::condition_variable cv_; std::deque<std::shared_ptr<Connection>> idle_;
    std::size_t capacity_=0,inUse_=0,waiting_=0; bool closing_=false; Factory factory_;
};

struct RateLimitDecision { bool allowed=false; std::uint64_t remaining=0; std::chrono::seconds retryAfter{0}; };
class FixedWindowLimiter {
public:
    FixedWindowLimiter(std::uint64_t limit,std::chrono::seconds window):limit_(limit),window_(window){}
    RateLimitDecision allow(const std::string& key);
private:
    struct Bucket { std::uint64_t used=0; std::chrono::steady_clock::time_point start; };
    std::mutex mutex_; std::unordered_map<std::string,Bucket> buckets_; std::uint64_t limit_; std::chrono::seconds window_;
};

} // namespace noe::web
