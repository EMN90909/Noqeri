#include "noqeri/observability.hpp"
#include <iomanip>
#include <cctype>
#include <stdexcept>
#include <random>
#include <sstream>

namespace noe::ops {
namespace { std::string escape(const std::string& value){std::string out;for(unsigned char c:value){if(c=='"'||c=='\\')out+='\\';if(c<32)out+=' ';else out+=static_cast<char>(c);}return out;} std::string id(){static std::atomic<std::uint64_t> seq{0};return std::to_string(++seq)+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());} std::string url(const std::string& value){std::ostringstream out;for(unsigned char c:value)if(std::isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~')out<<c;else out<<'%'<<std::uppercase<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(c)<<std::nouppercase<<std::dec;return out.str();} }
std::string errorJson(const ErrorEvent& event){std::string out="{\"code\":\""+escape(event.code)+"\",\"message\":\""+escape(event.message)+"\",\"trace_id\":\""+escape(event.traceId)+"\",\"request_id\":\""+escape(event.requestId)+"\",\"attributes\":{";bool first=true;for(const auto& [key,value]:event.attributes){if(!first)out+=',';first=false;out+='"'+escape(key)+"\":\""+escape(value)+'"';}return out+"}}";}
std::string Tracer::start(std::string name,std::map<std::string,std::string> attributes){const auto span=id();std::lock_guard<std::mutex> lock(mutex_);active_[span]=std::chrono::steady_clock::now();if(sink_)sink_("{\"event\":\"span_start\",\"span_id\":\""+span+"\",\"name\":\""+escape(name)+"\"}");return span;}
void Tracer::finish(const std::string& spanId,bool error){std::lock_guard<std::mutex> lock(mutex_);auto it=active_.find(spanId);if(it==active_.end())return;const auto duration=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-it->second).count();if(sink_)sink_("{\"event\":\"span_end\",\"span_id\":\""+escape(spanId)+"\",\"duration_us\":"+std::to_string(duration)+",\"error\":"+(error?"true":"false")+"}");active_.erase(it);}
JobQueue::JobQueue(std::size_t workers,std::size_t limit):limit_(limit){if(!workers||workers>128||!limit)throw std::invalid_argument("invalid job queue size");for(std::size_t i=0;i<workers;++i)workers_.emplace_back([this]{for(;;){Job job;{std::unique_lock<std::mutex> lock(mutex_);cv_.wait(lock,[this]{return stopping_||!jobs_.empty();});if(jobs_.empty()&&stopping_)return;job=std::move(jobs_.front());jobs_.pop_front();}web::Cancellation cancellation;for(unsigned attempt=0;attempt<job.options.maxAttempts&&!cancellation.requested();++attempt){if(job.fn(cancellation))break;if(attempt+1<job.options.maxAttempts)std::this_thread::sleep_for(job.options.retryDelay);}}});}
JobQueue::~JobQueue(){shutdown(true);}
bool JobQueue::submit(std::function<bool(web::Cancellation&)> job,JobOptions options){if(!job||!options.maxAttempts)return false;std::lock_guard<std::mutex> lock(mutex_);if(stopping_||jobs_.size()>=limit_)return false;jobs_.push_back({std::move(job),options});cv_.notify_one();return true;}
void JobQueue::shutdown(bool graceful){{std::lock_guard<std::mutex> lock(mutex_);if(stopping_)return;stopping_=true;if(!graceful)jobs_.clear();}cv_.notify_all();for(auto& worker:workers_)if(worker.joinable())worker.join();}
std::size_t JobQueue::pending() const{std::lock_guard<std::mutex> lock(mutex_);return jobs_.size();}
std::string oauthAuthorizeUrl(const OAuth2Config& config,const std::string& state,const std::string& codeChallenge){return config.authorizationEndpoint+"?response_type=code&client_id="+url(config.clientId)+"&redirect_uri="+url(config.redirectUri)+"&scope="+url(config.scope)+"&state="+url(state)+"&code_challenge="+url(codeChallenge)+"&code_challenge_method=S256";}
bool oauthStateMatches(const std::string& expected,const std::string& received){if(expected.size()!=received.size())return false;unsigned char diff=0;for(std::size_t i=0;i<expected.size();++i)diff|=static_cast<unsigned char>(expected[i]^received[i]);return diff==0;}
}
