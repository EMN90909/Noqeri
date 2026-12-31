#include "noqeri/http_runtime.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <limits>

namespace noe::web {
namespace {
std::string lower(std::string value) { for(char& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return value; }
std::vector<std::string> segments(const std::string& value) { std::vector<std::string> out; std::stringstream in(value); std::string part; while(std::getline(in,part,'/')) if(!part.empty()) out.push_back(part); return out; }
bool validToken(const std::string& value) { return !value.empty()&&std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_'||c=='.';}); }
}

bool Cancellation::waitFor(std::chrono::milliseconds timeout) const { std::unique_lock<std::mutex> lock(mutex_); return cv_.wait_for(lock,timeout,[this]{return requested();}); }
bool BodyStream::push(std::string chunk,Cancellation* cancellation) {
    if(chunk.empty())return true;
    std::unique_lock<std::mutex> lock(mutex_);
    if(closed_||chunk.size()>maxBytes_||queuedBytes_+chunk.size()>maxBytes_)return false;
    if(cancellation&&cancellation->requested())return false;
    queuedBytes_+=chunk.size(); chunks_.push_back(std::move(chunk)); cv_.notify_one(); return true;
}
std::optional<std::string> BodyStream::read(Cancellation* cancellation) {
    std::unique_lock<std::mutex> lock(mutex_);
    while(chunks_.empty()&&!closed_) { if(cancellation&&cancellation->requested())return std::nullopt; cv_.wait_for(lock,std::chrono::milliseconds(50)); }
    if(chunks_.empty())return std::nullopt;
    auto value=std::move(chunks_.front()); chunks_.pop_front(); queuedBytes_-=value.size(); return value;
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

bool Http1Parser::feed(const char* data,std::size_t size) {
    if(failed_)return false;
    const auto max=std::numeric_limits<std::size_t>::max();
    if((!data&&size)||limits_.maxHeaderBytes>(max-limits_.maxBodyBytes)/2) {
        failed_=true;error_="invalid HTTP buffer limits";return false;
    }
    const auto cap=limits_.maxBodyBytes+2*limits_.maxHeaderBytes;
    if(buffer_.size()>cap||size>cap-buffer_.size()) {
        failed_=true;error_="HTTP input exceeds buffer limit";return false;
    }
    if(size)buffer_.append(data,size);
    return true;
}
bool Http1Parser::next(HttpRequest& request) {
    if(failed_)return false;
    try{return parseOne(request);}
    catch(const std::exception& e){failed_=true;error_=e.what();return false;}
}
bool Http1Parser::parseOne(HttpRequest& request) {
    const auto end=buffer_.find("\r\n\r\n");
    if(end==std::string::npos) {
        if(buffer_.size()>limits_.maxHeaderBytes)throw std::runtime_error("HTTP headers exceed configured limit");
        return false;
    }
    if(end>limits_.maxHeaderBytes||limits_.maxHeaderBytes-end<4)
        throw std::runtime_error("HTTP headers exceed configured limit");
    for(std::size_t i=0;i<end+4;++i) {
        if((buffer_[i]=='\r'&&(i+1>=end+4||buffer_[i+1]!='\n'))||
           (buffer_[i]=='\n'&&(i==0||buffer_[i-1]!='\r')))
            throw std::runtime_error("invalid HTTP header line ending");
    }
    auto token=[](const std::string& v){
        return !v.empty()&&std::all_of(v.begin(),v.end(),[](unsigned char c){
            return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||
                std::string("!#$%&'*+-.^_`|~").find(static_cast<char>(c))!=std::string::npos;
        });
    };
    auto trim=[](std::string v){
        const auto first=v.find_first_not_of(" \t");
        if(first==std::string::npos)return std::string{};
        return v.substr(first,v.find_last_not_of(" \t")-first+1);
    };
    std::istringstream in(buffer_.substr(0,end));
    std::string line;
    if(!std::getline(in,line))throw std::runtime_error("missing request line");
    if(!line.empty()&&line.back()=='\r')line.pop_back();
    HttpRequest parsed;
    const auto sep1=line.find(' ');
    const auto sep2=sep1==std::string::npos?sep1:line.find(' ',sep1+1);
    if(sep1==std::string::npos||sep2==std::string::npos||line.find(' ',sep2+1)!=std::string::npos)
        throw std::runtime_error("invalid HTTP request line");
    parsed.method=line.substr(0,sep1);
    parsed.target=line.substr(sep1+1,sep2-sep1-1);
    parsed.version=line.substr(sep2+1);
    if(!token(parsed.method)||(parsed.version!="HTTP/1.1"&&parsed.version!="HTTP/1.0")||
       parsed.target.empty()||(parsed.target.front()!='/'&&!(parsed.method=="OPTIONS"&&parsed.target=="*"))||
       std::any_of(parsed.target.begin(),parsed.target.end(),[](unsigned char c){return c<=32||c>=127;}))
        throw std::runtime_error("invalid HTTP request line");
    parsed.keepAlive=parsed.version=="HTTP/1.1";
    std::size_t contentLength=0; bool hasLength=false,chunked=false,close=false,keep=false; std::size_t count=0;
    while(std::getline(in,line)) {
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||++count>limits_.maxHeaders)throw std::runtime_error("invalid or excessive HTTP headers");
        const auto colon=line.find(':');
        if(colon==std::string::npos||!token(line.substr(0,colon)))throw std::runtime_error("invalid HTTP header name");
        auto key=lower(line.substr(0,colon)); auto value=line.substr(colon+1);
        if(std::any_of(value.begin(),value.end(),[](unsigned char c){return c==127||(c<32&&c!=9);}))
            throw std::runtime_error("control byte in HTTP header");
        value=trim(std::move(value));
        // A map cannot preserve repeated fields. Reject ambiguous repetitions
        // rather than accepting a different interpretation from an ingress.
        if(!parsed.headers.emplace(key,value).second)throw std::runtime_error("duplicate HTTP header");
        if(key=="transfer-encoding") {
            if(parsed.version!="HTTP/1.1"||lower(value)!="chunked")throw std::runtime_error("unsupported transfer encoding");
            chunked=true;
        }
        if(key=="content-length") {
            if(value.empty())throw std::runtime_error("invalid content length");
            hasLength=true;
            for(const unsigned char c:value) {
                if(c<'0'||c>'9')throw std::runtime_error("invalid content length");
                const std::size_t digit=c-'0';
                if(digit>limits_.maxBodyBytes||contentLength>(limits_.maxBodyBytes-digit)/10)
                    throw std::runtime_error("request body exceeds limit");
                contentLength=contentLength*10+digit;
            }
        }
        if(key=="host"&&(value.empty()||std::any_of(value.begin(),value.end(),[](unsigned char c){return c<=32||c>=127||c==',';})))
            throw std::runtime_error("invalid HTTP Host header");
        if(key=="connection") {
            std::istringstream values(lower(value));std::string part;
            while(std::getline(values,part,',')) {
                part=trim(std::move(part));
                if(part=="close")close=true;
                else if(part=="keep-alive")keep=true;
                else throw std::runtime_error("unsupported Connection directive");
            }
        }
    }
    if(parsed.version=="HTTP/1.1"&&parsed.headers.count("host")==0)throw std::runtime_error("missing HTTP Host header");
    if(chunked&&hasLength)throw std::runtime_error("content length with chunked transfer is ambiguous");
    if(close)parsed.keepAlive=false; else if(keep)parsed.keepAlive=true;
    const auto bodyStart=end+4;
    if(!chunked) {
        if(contentLength>buffer_.size()-bodyStart)return false;
        parsed.body=buffer_.substr(bodyStart,contentLength); buffer_.erase(0,bodyStart+contentLength);
    } else {
        std::size_t cursor=bodyStart; std::string decoded;
        for(;;) {
            const auto lineEnd=buffer_.find("\r\n",cursor);
            if(lineEnd==std::string::npos) {
                if(buffer_.size()-cursor>16)throw std::runtime_error("invalid chunk size");
                return false;
            }
            const auto sizeText=buffer_.substr(cursor,lineEnd-cursor);
            if(sizeText.empty()||sizeText.size()>16)throw std::runtime_error("invalid chunk size");
            std::size_t chunkSize=0;
            const auto remaining=limits_.maxBodyBytes-decoded.size();
            for(const unsigned char c:sizeText) {
                std::size_t digit=16;
                if(c>='0'&&c<='9')digit=c-'0';
                else if(c>='a'&&c<='f')digit=c-'a'+10;
                else if(c>='A'&&c<='F')digit=c-'A'+10;
                if(digit>=16||digit>remaining||chunkSize>(remaining-digit)/16)
                    throw std::runtime_error("invalid or excessive chunk size");
                chunkSize=chunkSize*16+digit;
            }
            const auto chunkStart=lineEnd+2;
            if(chunkStart>buffer_.size()||chunkSize>buffer_.size()-chunkStart||
               buffer_.size()-chunkStart-chunkSize<2)return false;
            if(buffer_.compare(chunkStart+chunkSize,2,"\r\n")!=0)
                throw std::runtime_error("unsupported trailer or invalid chunk terminator");
            decoded.append(buffer_,chunkStart,chunkSize); cursor=chunkStart+chunkSize+2;
            if(chunkSize==0) { parsed.body=std::move(decoded); buffer_.erase(0,cursor); break; }
        }
        parsed.chunked=true;
    }
    request=std::move(parsed); return true;
}
std::optional<std::vector<MultipartPart>> parseMultipart(const HttpRequest& request,std::size_t maxParts) {
    const auto typeIt=request.headers.find("content-type"); if(typeIt==request.headers.end())return std::nullopt;
    const auto type=lower(typeIt->second); const auto marker=type.find("boundary=");
    if(type.rfind("multipart/form-data",0)!=0||marker==std::string::npos)return std::nullopt;
    auto boundary=typeIt->second.substr(marker+9); if(!boundary.empty()&&boundary.front()=='\"'&&boundary.back()=='\"')boundary=boundary.substr(1,boundary.size()-2);
    if(boundary.empty()||boundary.size()>70)return std::nullopt;
    const std::string delimiter="--"+boundary; std::vector<MultipartPart> parts; std::size_t cursor=0;
    while(cursor<request.body.size()) {
        const auto start=request.body.find(delimiter,cursor); if(start==std::string::npos)break;
        cursor=start+delimiter.size(); if(request.body.compare(cursor,2,"--")==0)break;
        if(request.body.compare(cursor,2,"\r\n")!=0)return std::nullopt;
        cursor+=2;
        const auto headersEnd=request.body.find("\r\n\r\n",cursor); if(headersEnd==std::string::npos)return std::nullopt;
        MultipartPart part; std::istringstream headers(request.body.substr(cursor,headersEnd-cursor)); std::string line;
        while(std::getline(headers,line)) { if(!line.empty()&&line.back()=='\r')line.pop_back(); const auto colon=line.find(':'); if(colon==std::string::npos)return std::nullopt; auto key=lower(line.substr(0,colon)); auto value=line.substr(colon+1); while(!value.empty()&&std::isspace(static_cast<unsigned char>(value.front())))value.erase(value.begin()); part.headers[key]=value; }
        const auto bodyStart=headersEnd+4; const auto next=request.body.find("\r\n"+delimiter,bodyStart); if(next==std::string::npos)return std::nullopt;
        part.body=request.body.substr(bodyStart,next-bodyStart); parts.push_back(std::move(part)); if(parts.size()>maxParts)return std::nullopt; cursor=next+2;
    }
    return parts;
}
bool streamMultipart(BodyStream& body,const std::string& contentType,std::size_t maxBytes,MultipartHeadersCallback onHeaders,MultipartChunkCallback onChunk,Cancellation* cancellation) {
    const auto type=lower(contentType); const auto marker=type.find("boundary="); if(type.rfind("multipart/form-data",0)!=0||marker==std::string::npos||!onHeaders||!onChunk)return false;
    auto boundary=contentType.substr(marker+9); if(!boundary.empty()&&boundary.front()=='"'&&boundary.back()=='"')boundary=boundary.substr(1,boundary.size()-2); if(boundary.empty()||boundary.size()>70)return false;
    const std::string delimiter="--"+boundary; std::string pending; std::size_t total=0; bool started=false,headersDone=false; std::map<std::string,std::string> headers;
    for(;;) {
        auto chunk=body.read(cancellation); if(!chunk)break; total+=chunk->size(); if(total>maxBytes)return false; pending+=*chunk;
        for(;;) {
            if(!started) { auto pos=pending.find(delimiter); if(pos==std::string::npos){if(pending.size()>delimiter.size())pending.erase(0,pending.size()-delimiter.size());break;} pending.erase(0,pos+delimiter.size()); if(pending.rfind("--",0)==0)return true; if(pending.rfind("\r\n",0)!=0)return false; pending.erase(0,2); started=true; }
            if(!headersDone) { auto end=pending.find("\r\n\r\n"); if(end==std::string::npos)break; std::istringstream input(pending.substr(0,end)); std::string line; while(std::getline(input,line)){if(!line.empty()&&line.back()=='\r')line.pop_back(); auto colon=line.find(':'); if(colon==std::string::npos)return false; auto key=lower(line.substr(0,colon)); auto value=line.substr(colon+1); while(!value.empty()&&std::isspace(static_cast<unsigned char>(value.front())))value.erase(value.begin()); headers[key]=value;} if(!onHeaders(headers))return false; pending.erase(0,end+4); headersDone=true; }
            const auto next=pending.find("\r\n"+delimiter); if(next==std::string::npos) { const auto safe=pending.size()>delimiter.size()+2?pending.size()-delimiter.size()-2:0; if(safe&& !onChunk(pending.data(),safe))return false; if(safe)pending.erase(0,safe); break; }
            if(next&&!onChunk(pending.data(),next))return false;
            pending.erase(0,next+2); started=false; headersDone=false; headers.clear();
        }
    }
    return false;
}
RateLimitDecision FixedWindowLimiter::allow(const std::string& key) { std::lock_guard<std::mutex> lock(mutex_); const auto now=std::chrono::steady_clock::now(); auto& bucket=buckets_[key]; if(bucket.start.time_since_epoch().count()==0||now-bucket.start>=window_){bucket.start=now;bucket.used=0;} if(bucket.used>=limit_){auto remain=std::chrono::duration_cast<std::chrono::seconds>(window_-(now-bucket.start));return {false,0,remain};} ++bucket.used; return {true,limit_-bucket.used,std::chrono::seconds(0)}; }
}
