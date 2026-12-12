#pragma once

#include "http_runtime.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace noe::ops {

struct ErrorEvent { std::string code,message,traceId,requestId; std::map<std::string,std::string> attributes; };
std::string errorJson(const ErrorEvent& event);

class Tracer {
public:
    explicit Tracer(std::function<void(std::string)> sink={}):sink_(std::move(sink)){}
    std::string start(std::string name,std::map<std::string,std::string> attributes={});
    void finish(const std::string& spanId,bool error=false);
private:
    std::mutex mutex_; std::function<void(std::string)> sink_; std::map<std::string,std::chrono::steady_clock::time_point> active_;
};

struct JobOptions { unsigned maxAttempts=3; std::chrono::milliseconds retryDelay{100}; };
class JobQueue {
public:
    explicit JobQueue(std::size_t workers=1,std::size_t limit=1024);
    ~JobQueue();
    bool submit(std::function<bool(web::Cancellation&)> job,JobOptions options={});
    void shutdown(bool graceful=true);
    std::size_t pending() const;
private:
    struct Job { std::function<bool(web::Cancellation&)> fn; JobOptions options; };
    mutable std::mutex mutex_; std::condition_variable cv_; std::vector<std::thread> workers_; std::deque<Job> jobs_; std::size_t limit_=0; bool stopping_=false;
};

// Durable, lease-based jobs. The journal is append-only and compacted on
// every mutation, so a committed enqueue survives process termination and an
// expired lease becomes claimable after restart.
struct DurableJob {
    std::string id, topic, payload, worker;
    unsigned maxAttempts=3, attempts=0;
    std::int64_t availableAt=0, leaseUntil=0;
    bool completed=false;
};
class DurableJobQueue {
public:
    explicit DurableJobQueue(std::filesystem::path directory);
    ~DurableJobQueue();
    bool enqueue(DurableJob job);
    std::optional<DurableJob> claim(const std::string& worker,std::int64_t nowSeconds,std::int64_t leaseSeconds);
    bool complete(const std::string& id,bool success,std::int64_t nowSeconds);
    std::size_t recover(std::int64_t nowSeconds);
    std::vector<DurableJob> pending() const;
private:
    bool loadLocked();
    bool persistLocked() const;
    std::filesystem::path directory_, stateFile_;
    mutable std::mutex mutex_;
    std::map<std::string,DurableJob> jobs_;
    int lockFd_=-1;
};

class OtlpExporter {
public:
    using Sender=std::function<bool(const std::string& endpoint,const std::string& body)>;
    explicit OtlpExporter(std::string endpoint={},Sender sender={});
    bool exportSpan(const std::string& traceId,const std::string& spanId,
                    const std::string& name,std::int64_t startUnixNano,
                    std::int64_t endUnixNano,bool error=false,
                    std::map<std::string,std::string> attributes={});
    std::size_t exported() const noexcept { return exported_.load(); }
private:
    std::string endpoint_; Sender sender_; std::atomic<std::size_t> exported_{0};
};

struct OAuth2Config { std::string authorizationEndpoint,clientId,redirectUri,scope="openid profile email"; };
struct OidcProvider {
    std::string issuer,authorizationEndpoint,tokenEndpoint,jwksUri;
};
struct OidcToken { std::string accessToken,idToken,tokenType; std::int64_t expiresIn=0; };
class OidcClient {
public:
    using Http=std::function<std::optional<std::string>(const std::string& url,const std::string& method,const std::string& body)>;
    explicit OidcClient(Http http={});
    std::optional<OidcProvider> discover(const std::string& issuer) const;
    std::optional<OidcToken> exchangeCode(const OidcProvider& provider,const OAuth2Config& config,
                                          const std::string& code,const std::string& verifier) const;
private:
    Http http_;
};
std::string oauthAuthorizeUrl(const OAuth2Config& config,const std::string& state,const std::string& codeChallenge);
bool oauthStateMatches(const std::string& expected,const std::string& received);

} // namespace noe::ops
