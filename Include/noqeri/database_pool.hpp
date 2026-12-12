#pragma once

#include "http_runtime.hpp"
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace noe::db {

struct Cell { std::string value; bool isNull=false; };
struct Row { std::vector<Cell> cells; };
struct Result { std::vector<Row> rows; std::uint64_t affected=0; };
class Connection {
public:
    virtual ~Connection()=default;
    virtual std::optional<Result> query(const std::string& sql,std::string* error)=0;
};

// A bounded, cancellation-aware pool. Connections are created once and
// returned to the pool after every operation; no adapter silently creates a
// connection per request.
class Pool {
public:
    using Factory=std::function<std::shared_ptr<Connection>()>;
    Pool(std::size_t capacity,Factory factory);
    ~Pool();
    std::optional<Result> query(const std::string& sql,web::Cancellation* cancellation=nullptr,
                                std::chrono::milliseconds timeout=std::chrono::seconds(5),std::string* error=nullptr);
    void close();
    std::size_t capacity() const noexcept { return capacity_; }
private:
    std::shared_ptr<Connection> acquire(web::Cancellation*,std::chrono::milliseconds);
    void release(std::shared_ptr<Connection>);
    mutable std::mutex mutex_; std::condition_variable cv_; std::vector<std::shared_ptr<Connection>> idle_;
    Factory factory_; std::size_t capacity_=0,inUse_=0; bool closed_=false;
};

// Real SQLite adapter. It enables WAL and busy timeouts and serializes use of
// each sqlite3 handle through Pool ownership.
std::unique_ptr<Pool> sqlitePool(const std::string& filename,std::size_t capacity=4,
                                 std::uint32_t busyTimeoutMs=5000);
// Real libpq adapter when PostgreSQL support is enabled at build time.
std::unique_ptr<Pool> postgresPool(const std::string& connectionString,std::size_t capacity=4);

// MongoDB and NoeQLx use their native wire/HTTP drivers through this bounded
// transport seam. The pool and cancellation semantics remain identical while
// the repository can ship without forcing either optional SDK on every host.
using DocumentTransport=std::function<std::optional<Result>(const std::string& operation,
                                                              const std::string& payload,
                                                              std::string* error)>;
std::unique_ptr<Pool> documentPool(DocumentTransport transport,std::size_t capacity=4);
std::unique_ptr<Pool> noeqlxPool(DocumentTransport transport,std::size_t capacity=4);

} // namespace noe::db
