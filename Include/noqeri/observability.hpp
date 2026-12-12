#pragma once

#include "http_runtime.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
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

struct OAuth2Config { std::string authorizationEndpoint,clientId,redirectUri,scope="openid profile email"; };
std::string oauthAuthorizeUrl(const OAuth2Config& config,const std::string& state,const std::string& codeChallenge);
bool oauthStateMatches(const std::string& expected,const std::string& received);

} // namespace noe::ops
