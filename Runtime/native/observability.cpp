#include "noqeri/observability.hpp"
#include <iomanip>
#include <cctype>
#include <stdexcept>
#include <random>
#include <sstream>
#include <fstream>
#include <cstdio>
#include <filesystem>
#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(NOQERI_HAS_CURL)
#include <curl/curl.h>
#endif

namespace noe::ops {
namespace { std::string escape(const std::string& value){std::string out;for(unsigned char c:value){if(c=='"'||c=='\\')out+='\\';if(c<32)out+=' ';else out+=static_cast<char>(c);}return out;} std::string id(){static std::atomic<std::uint64_t> seq{0};return std::to_string(++seq)+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());} std::string url(const std::string& value){std::ostringstream out;for(unsigned char c:value)if(std::isalnum(c)||c=='-'||c=='_'||c=='.'||c=='~')out<<c;else out<<'%'<<std::uppercase<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(c)<<std::nouppercase<<std::dec;return out.str();} }
namespace {
std::optional<std::string> jsonString(const std::string& json,const std::string& key) { const auto marker="\""+key+"\""; auto pos=json.find(marker); if(pos==std::string::npos)return std::nullopt; pos=json.find(':',pos+marker.size()); if(pos==std::string::npos)return std::nullopt; ++pos; while(pos<json.size()&&std::isspace(static_cast<unsigned char>(json[pos])))++pos; if(pos>=json.size()||json[pos++]!='"')return std::nullopt; std::string result; for(;pos<json.size();++pos) { const char c=json[pos]; if(c=='"')return result; if(c=='\\'&&pos+1<json.size())result+=json[++pos]; else result+=c; if(result.size()>8192)return std::nullopt; } return std::nullopt; }
std::int64_t jsonNumber(const std::string& json,const std::string& key) { const auto marker="\""+key+"\""; auto pos=json.find(marker); if(pos==std::string::npos)return 0; pos=json.find(':',pos+marker.size()); if(pos==std::string::npos)return 0; try{return std::stoll(json.substr(pos+1));}catch(...){return 0;} }
#if defined(NOQERI_HAS_CURL)
size_t curlWrite(char* data,size_t size,size_t count,void* user) { auto* out=static_cast<std::string*>(user); const auto bytes=size*count; if(out->size()+bytes>1024*1024)return 0; out->append(data,bytes); return bytes; }
std::optional<std::string> curlHttp(const std::string& endpoint,const std::string& method,const std::string& body) { if(endpoint.rfind("https://",0)!=0)return std::nullopt; static std::once_flag init; std::call_once(init,[]{curl_global_init(CURL_GLOBAL_DEFAULT);}); CURL* curl=curl_easy_init(); if(!curl)return std::nullopt; std::string response; curl_slist* headers=nullptr; headers=curl_slist_append(headers,"Accept: application/json"); if(method=="POST")headers=curl_slist_append(headers,"Content-Type: application/x-www-form-urlencoded"); curl_easy_setopt(curl,CURLOPT_URL,endpoint.c_str()); curl_easy_setopt(curl,CURLOPT_CUSTOMREQUEST,method.c_str()); curl_easy_setopt(curl,CURLOPT_HTTPHEADER,headers); curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,curlWrite); curl_easy_setopt(curl,CURLOPT_WRITEDATA,&response); curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L); curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L); curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L); curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,5000L); curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,15000L); if(method=="POST"){curl_easy_setopt(curl,CURLOPT_POSTFIELDS,body.c_str());curl_easy_setopt(curl,CURLOPT_POSTFIELDSIZE,static_cast<long>(body.size()));} const auto result=curl_easy_perform(curl); long status=0; curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status); curl_slist_free_all(headers); curl_easy_cleanup(curl); if(result!=CURLE_OK||status<200||status>=300)return std::nullopt; return response; }
#endif
}
std::string errorJson(const ErrorEvent& event){std::string out="{\"code\":\""+escape(event.code)+"\",\"message\":\""+escape(event.message)+"\",\"trace_id\":\""+escape(event.traceId)+"\",\"request_id\":\""+escape(event.requestId)+"\",\"attributes\":{";bool first=true;for(const auto& [key,value]:event.attributes){if(!first)out+=',';first=false;out+='"'+escape(key)+"\":\""+escape(value)+'"';}return out+"}}";}
std::string Tracer::start(std::string name,std::map<std::string,std::string> attributes){const auto span=id();std::lock_guard<std::mutex> lock(mutex_);active_[span]=std::chrono::steady_clock::now();if(sink_){std::string event="{\"event\":\"span_start\",\"span_id\":\""+span+"\",\"name\":\""+escape(name)+"\"";for(const auto& [key,value]:attributes)event+=" ,\""+escape(key)+"\":\""+escape(value)+"\"";sink_(event+"}");}return span;}
void Tracer::finish(const std::string& spanId,bool error){std::lock_guard<std::mutex> lock(mutex_);auto it=active_.find(spanId);if(it==active_.end())return;const auto duration=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-it->second).count();if(sink_)sink_("{\"event\":\"span_end\",\"span_id\":\""+escape(spanId)+"\",\"duration_us\":"+std::to_string(duration)+",\"error\":"+(error?"true":"false")+"}");active_.erase(it);}
JobQueue::JobQueue(std::size_t workers,std::size_t limit):limit_(limit){if(!workers||workers>128||!limit)throw std::invalid_argument("invalid job queue size");for(std::size_t i=0;i<workers;++i)workers_.emplace_back([this]{for(;;){Job job;{std::unique_lock<std::mutex> lock(mutex_);cv_.wait(lock,[this]{return stopping_||!jobs_.empty();});if(jobs_.empty()&&stopping_)return;job=std::move(jobs_.front());jobs_.pop_front();}web::Cancellation cancellation;for(unsigned attempt=0;attempt<job.options.maxAttempts&&!cancellation.requested();++attempt){if(job.fn(cancellation))break;if(attempt+1<job.options.maxAttempts)std::this_thread::sleep_for(job.options.retryDelay);}}});}
JobQueue::~JobQueue(){shutdown(true);}
bool JobQueue::submit(std::function<bool(web::Cancellation&)> job,JobOptions options){if(!job||!options.maxAttempts)return false;std::lock_guard<std::mutex> lock(mutex_);if(stopping_||jobs_.size()>=limit_)return false;jobs_.push_back({std::move(job),options});cv_.notify_one();return true;}
void JobQueue::shutdown(bool graceful){{std::lock_guard<std::mutex> lock(mutex_);if(stopping_)return;stopping_=true;if(!graceful)jobs_.clear();}cv_.notify_all();for(auto& worker:workers_)if(worker.joinable())worker.join();}
std::size_t JobQueue::pending() const{std::lock_guard<std::mutex> lock(mutex_);return jobs_.size();}
namespace {
std::string journalField(const std::string& value) { std::string out=value; for(char& c:out) if(c=='\t'||c=='\r'||c=='\n') c=' '; return out; }
std::vector<std::string> splitTab(const std::string& line) { std::vector<std::string> out; std::size_t start=0; for(;;) { auto end=line.find('\t',start); if(end==std::string::npos) { out.push_back(line.substr(start)); return out; } out.push_back(line.substr(start,end-start)); start=end+1; } }
std::int64_t toInt(const std::string& value) { try { return std::stoll(value); } catch(...) { return 0; } }
}
DurableJobQueue::DurableJobQueue(std::filesystem::path directory):directory_(std::move(directory)),stateFile_(directory_/"jobs.journal") {
    std::lock_guard<std::mutex> lock(mutex_); std::filesystem::create_directories(directory_);
#if defined(__unix__) || defined(__APPLE__)
    lockFd_=::open((directory_/"jobs.lock").c_str(),O_CREAT|O_RDWR,0600); if(lockFd_>=0)::flock(lockFd_,LOCK_EX);
#endif
    loadLocked();
#if defined(__unix__) || defined(__APPLE__)
    if(lockFd_>=0)::flock(lockFd_,LOCK_UN);
#endif
}
DurableJobQueue::~DurableJobQueue() {
#if defined(__unix__) || defined(__APPLE__)
    if(lockFd_>=0)::close(lockFd_);
#endif
}
bool DurableJobQueue::loadLocked() {
    jobs_.clear(); std::ifstream input(stateFile_); std::string line;
    while(std::getline(input,line)) {
        // A process killed while appending must not turn a partially written
        // final record into a valid job. A complete record always ends in the
        // journal's newline delimiter; malformed complete records are ignored.
        if(input.eof()) continue;
        auto fields=splitTab(line);
        if(fields.size()!=10||fields[0]!="job") continue;
        DurableJob job; job.id=fields[1]; job.topic=fields[2]; job.payload=fields[3]; job.worker=fields[4]; job.maxAttempts=static_cast<unsigned>(toInt(fields[5])); job.attempts=static_cast<unsigned>(toInt(fields[6])); job.availableAt=toInt(fields[7]); job.leaseUntil=toInt(fields[8]); job.completed=toInt(fields[9])!=0; jobs_[job.id]=std::move(job);
    }
    return true;
}
bool DurableJobQueue::persistLocked() const {
    std::string temporary=stateFile_.string()+".tmp.";
#if defined(__unix__) || defined(__APPLE__)
    temporary+=std::to_string(static_cast<long long>(::getpid()));
#else
    temporary+="process";
#endif
#if defined(__unix__) || defined(__APPLE__)
    if(lockFd_>=0&&::flock(lockFd_,LOCK_EX)!=0)return false;
#endif
    std::ofstream output(temporary,std::ios::trunc); if(!output){
#if defined(__unix__) || defined(__APPLE__)
        if(lockFd_>=0)::flock(lockFd_,LOCK_UN);
#endif
        return false;
    }
    for(const auto& [id,job]:jobs_) output<<"job\t"<<journalField(job.id)<<'\t'<<journalField(job.topic)<<'\t'<<journalField(job.payload)<<'\t'<<journalField(job.worker)<<'\t'<<job.maxAttempts<<'\t'<<job.attempts<<'\t'<<job.availableAt<<'\t'<<(job.completed?0:job.leaseUntil)<<'\t'<<(job.completed?1:0)<<'\n';
    output.flush(); if(!output){output.close();std::filesystem::remove(temporary);
#if defined(__unix__) || defined(__APPLE__)
        if(lockFd_>=0)::flock(lockFd_,LOCK_UN);
#endif
        return false;
    } output.close();
#if defined(__unix__) || defined(__APPLE__)
    const int dataFd=::open(temporary.c_str(),O_RDONLY); if(dataFd<0||::fsync(dataFd)!=0){if(dataFd>=0)::close(dataFd);std::filesystem::remove(temporary);if(lockFd_>=0)::flock(lockFd_,LOCK_UN);return false;} ::close(dataFd);
#endif
    std::error_code error; std::filesystem::rename(temporary,stateFile_,error); if(error) { std::filesystem::remove(stateFile_,error); error.clear(); std::filesystem::rename(temporary,stateFile_,error); }
#if defined(__unix__) || defined(__APPLE__)
    if(!error){const int dirFd=::open(directory_.c_str(),O_RDONLY|O_DIRECTORY);if(dirFd>=0){::fsync(dirFd);::close(dirFd);}} if(lockFd_>=0)::flock(lockFd_,LOCK_UN);
#endif
    return !error;
}
bool DurableJobQueue::enqueue(DurableJob job) { if(job.id.empty()||job.topic.empty()||!job.maxAttempts)return false; std::lock_guard<std::mutex> lock(mutex_); if(jobs_.count(job.id))return false; job.completed=false; jobs_.emplace(job.id,std::move(job)); return persistLocked(); }
std::optional<DurableJob> DurableJobQueue::claim(const std::string& worker,std::int64_t nowSeconds,std::int64_t leaseSeconds) { if(worker.empty()||leaseSeconds<=0)return std::nullopt; std::lock_guard<std::mutex> lock(mutex_); for(auto& [id,job]:jobs_) { if(job.completed||job.attempts>=job.maxAttempts||job.availableAt>nowSeconds)continue; if(job.leaseUntil>nowSeconds&&!job.worker.empty())continue; job.worker=worker; ++job.attempts; job.leaseUntil=nowSeconds+leaseSeconds; if(!persistLocked())return std::nullopt; return job; } return std::nullopt; }
bool DurableJobQueue::complete(const std::string& id,bool success,std::int64_t nowSeconds) { std::lock_guard<std::mutex> lock(mutex_); auto it=jobs_.find(id); if(it==jobs_.end()||it->second.completed)return false; auto& job=it->second; job.worker.clear(); job.leaseUntil=0; if(success||job.attempts>=job.maxAttempts)job.completed=true; else job.availableAt=nowSeconds+static_cast<std::int64_t>(job.attempts); return persistLocked(); }
std::size_t DurableJobQueue::recover(std::int64_t nowSeconds) { std::lock_guard<std::mutex> lock(mutex_); std::size_t count=0; for(auto& [id,job]:jobs_) if(!job.completed&&job.leaseUntil&&job.leaseUntil<=nowSeconds) { job.worker.clear(); job.leaseUntil=0; ++count; } if(count)persistLocked(); return count; }
std::vector<DurableJob> DurableJobQueue::pending() const { std::lock_guard<std::mutex> lock(mutex_); std::vector<DurableJob> result; for(const auto& [id,job]:jobs_)if(!job.completed)result.push_back(job); return result; }
OtlpExporter::OtlpExporter(std::string endpoint,Sender sender):endpoint_(std::move(endpoint)),sender_(std::move(sender)){
#if defined(NOQERI_HAS_CURL)
    if(!sender_)sender_=[](const std::string& endpoint,const std::string& body){return curlHttp(endpoint,"POST",body).has_value();};
#endif
}
bool OtlpExporter::exportSpan(const std::string& traceId,const std::string& spanId,const std::string& name,std::int64_t startUnixNano,std::int64_t endUnixNano,bool error,std::map<std::string,std::string> attributes) {
    if(endpoint_.empty()||traceId.empty()||spanId.empty()||name.empty()||endUnixNano<startUnixNano)return false;
    std::string body="{\"resourceSpans\":[{\"scopeSpans\":[{\"spans\":[{\"traceId\":\""+escape(traceId)+"\",\"spanId\":\""+escape(spanId)+"\",\"name\":\""+escape(name)+"\",\"startTimeUnixNano\":\""+std::to_string(startUnixNano)+"\",\"endTimeUnixNano\":\""+std::to_string(endUnixNano)+"\",\"status\":{\"code\":"+(error?"2":"1")+"},\"attributes\":[";
    bool first=true; for(const auto& [key,value]:attributes) { if(!first)body+=','; first=false; body+="{\"key\":\""+escape(key)+"\",\"value\":{\"stringValue\":\""+escape(value)+"\"}}"; } body+="]}]}]}]}";
    if(!sender_||!sender_(endpoint_,body))return false;
    ++exported_;
    return true;
}
OidcClient::OidcClient(Http http):http_(std::move(http)) {
#if defined(NOQERI_HAS_CURL)
    if(!http_)http_=curlHttp;
#endif
}
std::optional<OidcProvider> OidcClient::discover(const std::string& issuer) const {
    if(!http_||issuer.empty()||issuer.size()>2048)return std::nullopt;
    auto base=issuer; while(!base.empty()&&base.back()=='/')base.pop_back();
    auto document=http_(base+"/.well-known/openid-configuration","GET","");
    if(!document||document->size()>1024*1024)return std::nullopt;
    auto authorization=jsonString(*document,"authorization_endpoint"),token=jsonString(*document,"token_endpoint"),jwks=jsonString(*document,"jwks_uri");
    if(!authorization||!token||!jwks)return std::nullopt;
    return OidcProvider{issuer,*authorization,*token,*jwks};
}
std::optional<OidcToken> OidcClient::exchangeCode(const OidcProvider& provider,const OAuth2Config& config,const std::string& code,const std::string& verifier) const {
    if(!http_||provider.tokenEndpoint.empty()||config.clientId.empty()||config.redirectUri.empty()||code.empty()||verifier.empty())return std::nullopt;
    const std::string body="grant_type=authorization_code&code="+url(code)+"&redirect_uri="+url(config.redirectUri)+"&client_id="+url(config.clientId)+"&code_verifier="+url(verifier);
    auto response=http_(provider.tokenEndpoint,"POST",body); if(!response)return std::nullopt;
    auto access=jsonString(*response,"access_token"),type=jsonString(*response,"token_type"); if(!access||!type)return std::nullopt;
    return OidcToken{*access,jsonString(*response,"id_token").value_or(""),*type,jsonNumber(*response,"expires_in")};
}
std::string oauthAuthorizeUrl(const OAuth2Config& config,const std::string& state,const std::string& codeChallenge){return config.authorizationEndpoint+"?response_type=code&client_id="+url(config.clientId)+"&redirect_uri="+url(config.redirectUri)+"&scope="+url(config.scope)+"&state="+url(state)+"&code_challenge="+url(codeChallenge)+"&code_challenge_method=S256";}
bool oauthStateMatches(const std::string& expected,const std::string& received){if(expected.size()!=received.size())return false;unsigned char diff=0;for(std::size_t i=0;i<expected.size();++i)diff|=static_cast<unsigned char>(expected[i]^received[i]);return diff==0;}
}
