#include "noqeri/http_runtime.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace noe::web {
namespace {
std::string lower(std::string value) { for(char& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return value; }
std::vector<std::string> segments(const std::string& value) { std::vector<std::string> out; std::stringstream in(value); std::string part; while(std::getline(in,part,'/')) if(!part.empty()) out.push_back(part); return out; }
bool validToken(const std::string& value) { return !value.empty()&&std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_'||c=='.';}); }
}

bool Cancellation::waitFor(std::chrono::milliseconds timeout) const { std::unique_lock<std::mutex> lock(mutex_); return cv_.wait_for(lock,timeout,[this]{return requested();}); }
bool BodyStream::push(std::string chunk,Cancellation* cancellation) {
    if(chunk.empty())return true; std::unique_lock<std::mutex> lock(mutex_);
    if(closed_||chunk.size()>maxBytes_||queuedBytes_+chunk.size()>maxBytes_)return false;
    if(cancellation&&cancellation->requested())return false;
    queuedBytes_+=chunk.size(); chunks_.push_back(std::move(chunk)); cv_.notify_one(); return true;
}
std::optional<std::string> BodyStream::read(Cancellation* cancellation) {
    std::unique_lock<std::mutex> lock(mutex_);
    while(chunks_.empty()&&!closed_) { if(cancellation&&cancellation->requested())return std::nullopt; cv_.wait_for(lock,std::chrono::milliseconds(50)); }
    if(chunks_.empty())return std::nullopt; auto value=std::move(chunks_.front()); chunks_.pop_front(); queuedBytes_-=value.size(); return value;
}
void BodyStream::close() { std::lock_guard<std::mutex> lock(mutex_); closed_=true; cv_.notify_all(); }
std::size_t BodyStream::queuedBytes() const { std::lock_guard<std::mutex> lock(mutex_); return queuedBytes_; }

std::optional<RouteMatch> Router::match(const std::string& pattern,const std::string& path) {
    const auto a=segments(pattern), b=segments(path); if(a.size()!=b.size())return std::nullopt; RouteMatch match;
    for(std::size_t i=0;i<a.size();++i) { if(a[i].empty())continue; if(a[i][0]==':') { const auto key=a[i].substr(1); if(!validToken(key)||!validToken(b[i])||!match.params.emplace(key,b[i]).second)return std::nullopt; } else if(a[i]!=b[i])return std::nullopt; }
    return match;
}
bool Router::add(std::string method,std::string pattern,HttpHandler handler) { if(method.empty()||pattern.empty()||!handler||pattern.front()!='/')return false; for(const auto& segment:segments(pattern)) if(segment.size()>1&&segment.front()==':'&&!validToken(segment.substr(1)))return false; routes_.push_back({lower(std::move(method)),std::move(pattern),std::move(handler)}); return true; }
void Router::use(HttpMiddleware middleware) { if(middleware)middleware_.push_back(std::move(middleware)); }
std::optional<HttpResponse> Router::dispatch(HttpRequest request,Cancellation& cancellation) const {
    for(const auto& route:routes_) { auto selection=match(route.pattern,request.target); if(!selection||lower(request.method)!=route.method)continue; request.params=std::move(selection->params); HttpHandler next=route.handler; for(auto it=middleware_.rbegin();it!=middleware_.rend();++it) { auto middleware=*it; auto downstream=next; next=[middleware,downstream](const HttpRequest& r,Cancellation& c){return middleware(r,c,downstream);}; } return next(request,cancellation); }
    return std::nullopt;
}

bool Http1Parser::feed(const char* data,std::size_t size) { if(failed_||(!data&&size)||buffer_.size()+size>limits_.maxHeaderBytes+limits_.maxBodyBytes+limits_.maxHeaderBytes)return false; buffer_.append(data,size); return true; }
bool Http1Parser::next(HttpRequest& request) { if(failed_)return false; try{return parseOne(request);}catch(const std::exception& e){failed_=true;error_=e.what();return false;} }
bool Http1Parser::parseOne(HttpRequest& request) {
    const auto end=buffer_.find("\r\n\r\n"); if(end==std::string::npos) { if(buffer_.size()>limits_.maxHeaderBytes)throw std::runtime_error("HTTP headers exceed configured limit"); return false; }
    std::istringstream in(buffer_.substr(0,end)); std::string line; if(!std::getline(in,line))throw std::runtime_error("missing request line"); if(!line.empty()&&line.back()=='\r')line.pop_back(); std::istringstream first(line); std::string extra; HttpRequest parsed; first>>parsed.method>>parsed.target>>parsed.version>>extra; if(extra!=""||(parsed.version!="HTTP/1.1"&&parsed.version!="HTTP/1.0")||parsed.method.empty()||parsed.target.empty())throw std::runtime_error("invalid HTTP request line");
    std::size_t contentLength=0; bool hasLength=false; std::size_t count=0; while(std::getline(in,line)) { if(!line.empty()&&line.back()=='\r')line.pop_back(); if(line.empty())break; if(++count>limits_.maxHeaders)throw std::runtime_error("too many HTTP headers"); const auto colon=line.find(':'); if(colon==std::string::npos)throw std::runtime_error("invalid HTTP header"); auto key=lower(line.substr(0,colon)); auto value=line.substr(colon+1); while(!value.empty()&&std::isspace(static_cast<unsigned char>(value.front())))value.erase(value.begin()); if(key=="transfer-encoding")throw std::runtime_error("chunked transfer requires streaming adapter"); if(key=="content-length") { if(hasLength||value.empty()||!std::all_of(value.begin(),value.end(),[](char c){return c>='0'&&c<='9';}))throw std::runtime_error("invalid content length"); hasLength=true; contentLength=static_cast<std::size_t>(std::stoull(value)); if(contentLength>limits_.maxBodyBytes)throw std::runtime_error("request body exceeds limit"); } parsed.headers[key]=value; if(key=="connection"&&lower(value)=="close")parsed.keepAlive=false; }
    if(parsed.version=="HTTP/1.0"&&parsed.headers["connection"]!="keep-alive")parsed.keepAlive=false; const std::size_t total=end+4+contentLength; if(buffer_.size()<total)return false; parsed.body=buffer_.substr(end+4,contentLength); buffer_.erase(0,total); request=std::move(parsed); return true;
}
RateLimitDecision FixedWindowLimiter::allow(const std::string& key) { std::lock_guard<std::mutex> lock(mutex_); const auto now=std::chrono::steady_clock::now(); auto& bucket=buckets_[key]; if(bucket.start.time_since_epoch().count()==0||now-bucket.start>=window_){bucket.start=now;bucket.used=0;} if(bucket.used>=limit_){auto remain=std::chrono::duration_cast<std::chrono::seconds>(window_-(now-bucket.start));return {false,0,remain};} ++bucket.used; return {true,limit_-bucket.used,std::chrono::seconds(0)}; }
}
