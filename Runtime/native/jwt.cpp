#include "noqeri/jwt.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>
#if defined(NOQERI_HAS_OPENSSL)
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rsa.h>
#include <openssl/bn.h>
#endif
#if defined(NOQERI_HAS_CURL)
#include <curl/curl.h>
#endif

namespace noe::auth {
namespace {
#if defined(NOQERI_HAS_CURL)
size_t jwksWrite(char* data,size_t size,size_t count,void* user) { auto* out=static_cast<std::string*>(user); const auto bytes=size*count; if(out->size()+bytes>1024*1024)return 0; out->append(data,bytes); return bytes; }
std::optional<std::string> fetchHttps(const std::string& url,std::uint32_t timeoutMs) {
    if(url.rfind("https://",0)!=0)return std::nullopt;
    static std::once_flag init; std::call_once(init,[]{curl_global_init(CURL_GLOBAL_DEFAULT);});
    CURL* curl=curl_easy_init(); if(!curl)return std::nullopt; std::string body;
    curl_easy_setopt(curl,CURLOPT_URL,url.c_str()); curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,jwksWrite); curl_easy_setopt(curl,CURLOPT_WRITEDATA,&body); curl_easy_setopt(curl,CURLOPT_FOLLOWLOCATION,0L); curl_easy_setopt(curl,CURLOPT_SSL_VERIFYPEER,1L); curl_easy_setopt(curl,CURLOPT_SSL_VERIFYHOST,2L); curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT_MS,static_cast<long>(timeoutMs)); curl_easy_setopt(curl,CURLOPT_TIMEOUT_MS,static_cast<long>(timeoutMs));
    const auto result=curl_easy_perform(curl); long status=0; curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status); curl_easy_cleanup(curl);
    if(result!=CURLE_OK||status<200||status>=300)return std::nullopt;
    return body;
}
#endif
std::string b64url(std::string text) { for(char& c:text) { if(c=='-')c='+'; else if(c=='_')c='/'; } while(text.size()%4)text+='='; return text; }
std::optional<std::string> decode64(const std::string& input) {
    const auto value=b64url(input); std::string out; out.resize(value.size()*3/4+3); int val=0,bits=-8; std::size_t n=0;
    for(unsigned char c:value) { if(c=='=')break; const auto pos=std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/").find(c); if(pos==std::string::npos)return std::nullopt; val=(val<<6)|static_cast<int>(pos); bits+=6; if(bits>=0){out[n++]=static_cast<char>((val>>bits)&0xff);bits-=8;} }
    out.resize(n); return out;
}
std::optional<std::size_t> keyPosition(const std::string& json,const std::string& key) {
    if(json.size()>1024*1024||key.empty())return std::nullopt;
    const auto pos=json.find("\""+key+"\""); if(pos==std::string::npos)return std::nullopt;
    return pos+key.size()+2;
}
std::optional<std::string> field(const std::string& json,const std::string& key) {
    auto pos=keyPosition(json,key); if(!pos)return std::nullopt; auto i=*pos;
    while(i<json.size()&&std::isspace(static_cast<unsigned char>(json[i])))++i;
    if(i>=json.size()||json[i++]!=':')return std::nullopt;
    while(i<json.size()&&std::isspace(static_cast<unsigned char>(json[i])))++i;
    if(i>=json.size()||json[i++]!='\"')return std::nullopt;
    std::string out;
    while(i<json.size()) { const char c=json[i++]; if(c=='\"')return out; if(c=='\\') { if(i>=json.size())return std::nullopt; const char escaped=json[i++]; if(escaped=='n')out+='\n'; else if(escaped=='r')out+='\r'; else if(escaped=='t')out+='\t'; else out+=escaped; } else out+=c; if(out.size()>4096)return std::nullopt; }
    return std::nullopt;
}
std::optional<std::int64_t> number(const std::string& json,const std::string& key) {
    auto pos=keyPosition(json,key); if(!pos)return std::nullopt; auto i=*pos; while(i<json.size()&&std::isspace(static_cast<unsigned char>(json[i])))++i;
    if(i>=json.size()||json[i++]!=':')return std::nullopt;
    while(i<json.size()&&std::isspace(static_cast<unsigned char>(json[i])))++i;
    const auto begin=i; if(i<json.size()&&(json[i]=='-'||json[i]=='+'))++i; const auto digits=i; while(i<json.size()&&std::isdigit(static_cast<unsigned char>(json[i])))++i;
    if(i==digits||i-begin>24)return std::nullopt;
    try{return std::stoll(json.substr(begin,i-begin));}catch(...){return std::nullopt;}
}
std::optional<std::vector<Jwk>> parseJwks(const std::string& json) {
    const auto keys=json.find("\"keys\""); if(keys==std::string::npos)return std::nullopt; const auto array=json.find('[',keys); if(array==std::string::npos)return std::nullopt;
    std::vector<Jwk> result; std::size_t cursor=array+1;
    while(cursor<json.size()&&result.size()<128) {
        while(cursor<json.size()&&(std::isspace(static_cast<unsigned char>(json[cursor]))||json[cursor]==','))++cursor;
        if(cursor>=json.size()||json[cursor]==']')break;
        if(json[cursor++]!='{')return std::nullopt;
        const auto begin=cursor-1; bool quoted=false,escaped=false; int depth=1;
        for(;cursor<json.size()&&depth;++cursor) { const char c=json[cursor]; if(quoted){if(escaped)escaped=false; else if(c=='\\')escaped=true; else if(c=='\"')quoted=false;} else if(c=='\"')quoted=true; else if(c=='{')++depth; else if(c=='}')--depth; }
        if(depth||cursor-begin>16384)return std::nullopt;
        const auto object=json.substr(begin,cursor-begin); Jwk key;
        if(auto v=field(object,"kid"))key.kid=*v;
        if(auto v=field(object,"kty"))key.kty=*v;
        if(auto v=field(object,"alg"))key.alg=*v;
        if(auto v=field(object,"k")) { auto decoded=decode64(*v); if(!decoded)return std::nullopt; key.secret=*decoded; }
        if(auto v=field(object,"n"))key.n=*v;
        if(auto v=field(object,"e"))key.e=*v;
        if(key.kid.empty()||key.alg.empty())return std::nullopt;
        result.push_back(std::move(key));
    }
    return result;
}
bool equal(const std::string& a,const std::string& b) { if(a.size()!=b.size())return false; unsigned char diff=0; for(std::size_t i=0;i<a.size();++i)diff|=static_cast<unsigned char>(a[i]^b[i]); return diff==0; }
#if defined(NOQERI_HAS_OPENSSL)
bool verifyHmac(const std::string& key,const std::string& input,const std::string& signature) { unsigned char digest[EVP_MAX_MD_SIZE]; unsigned int len=0; HMAC(EVP_sha256(),key.data(),static_cast<int>(key.size()),reinterpret_cast<const unsigned char*>(input.data()),input.size(),digest,&len); return equal(std::string(reinterpret_cast<char*>(digest),len),signature); }
bool verifyRsa(const Jwk& key,const std::string& input,const std::string& signature) {
    auto n=decode64(key.n),e=decode64(key.e); if(!n||!e)return false; RSA* rsa=RSA_new(); BIGNUM* bnN=BN_bin2bn(reinterpret_cast<const unsigned char*>(n->data()),n->size(),nullptr); BIGNUM* bnE=BN_bin2bn(reinterpret_cast<const unsigned char*>(e->data()),e->size(),nullptr); if(!rsa||!bnN||!bnE){RSA_free(rsa);BN_free(bnN);BN_free(bnE);return false;} RSA_set0_key(rsa,bnN,bnE,nullptr); EVP_PKEY* pkey=EVP_PKEY_new(); if(!pkey||EVP_PKEY_assign_RSA(pkey,rsa)!=1){EVP_PKEY_free(pkey);RSA_free(rsa);return false;} EVP_MD_CTX* ctx=EVP_MD_CTX_new(); bool ok=ctx&&EVP_DigestVerifyInit(ctx,nullptr,EVP_sha256(),nullptr,pkey)==1&&EVP_DigestVerifyUpdate(ctx,input.data(),input.size())==1&&EVP_DigestVerifyFinal(ctx,reinterpret_cast<const unsigned char*>(signature.data()),signature.size())==1; EVP_MD_CTX_free(ctx);EVP_PKEY_free(pkey);return ok;
}
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif
}
void JwksKeySet::replace(std::vector<Jwk> keys) { std::lock_guard<std::mutex> lock(mutex_); keys_.clear(); for(auto& key:keys)if(!key.kid.empty()&&!key.alg.empty())keys_[key.kid]=std::move(key); }
bool JwksKeySet::rotate(const Jwk& key) { if(key.kid.empty()||key.alg.empty())return false; std::lock_guard<std::mutex> lock(mutex_); keys_[key.kid]=key; return true; }
std::optional<Jwk> JwksKeySet::find(const std::string& kid) const { std::lock_guard<std::mutex> lock(mutex_); auto it=keys_.find(kid); return it==keys_.end()?std::nullopt:std::optional<Jwk>(it->second); }
bool JwtVerifier::setJwksUrl(std::string url,std::uint32_t timeoutMs) {
    if(url.rfind("https://",0)!=0||url.size()>2048||timeoutMs==0||timeoutMs>120000)return false;
#if defined(NOQERI_HAS_CURL)
    std::lock_guard<std::mutex> lock(refreshMutex_); jwksUrl_=std::move(url); jwksTimeoutMs_=timeoutMs; fetcher_=[this] { return fetchHttps(jwksUrl_,jwksTimeoutMs_); }; lastRefresh_=0; return true;
#else
    (void)url; (void)timeoutMs; return false;
#endif
}
bool JwtVerifier::refreshJwks(std::int64_t nowSeconds,std::string* error) const {
    Fetcher fetcher;
    {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        if(!fetcher_) { if(error)*error="JWKS fetcher is not configured"; return false; }
        if(lastRefresh_&&nowSeconds-lastRefresh_<policy_.jwksRefreshSeconds)return true;
        lastRefresh_=nowSeconds; fetcher=fetcher_;
    }
    auto document=fetcher();
    if(!document) {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        if(error)*error="JWKS fetch failed";
        return lastSuccessfulRefresh_&&nowSeconds-lastSuccessfulRefresh_<=policy_.jwksStaleGraceSeconds;
    }
    auto keys=parseJwks(*document);
    if(!keys||keys->empty()) {
        std::lock_guard<std::mutex> lock(refreshMutex_);
        if(error)*error="JWKS document is invalid or empty";
        return lastSuccessfulRefresh_&&nowSeconds-lastSuccessfulRefresh_<=policy_.jwksStaleGraceSeconds;
    }
    keys_.replace(std::move(*keys));
    { std::lock_guard<std::mutex> lock(refreshMutex_); lastSuccessfulRefresh_=nowSeconds; }
    return true;
}
std::optional<JwtClaims> JwtVerifier::verify(const std::string& compact,std::int64_t nowSeconds,std::string* error) const {
    auto fail=[&](const char* message)->std::optional<JwtClaims>{if(error)*error=message;return std::nullopt;};
    refreshJwks(nowSeconds,nullptr);
    const auto first=compact.find('.'),second=compact.find('.',first==std::string::npos?first:first+1); if(first==std::string::npos||second==std::string::npos||compact.find('.',second+1)!=std::string::npos)return fail("malformed JWT"); const auto header=decode64(compact.substr(0,first)),payload=decode64(compact.substr(first+1,second-first-1)),signature=decode64(compact.substr(second+1)); if(!header||!payload||!signature)return fail("invalid base64url JWT"); const auto alg=field(*header,"alg"),kid=field(*header,"kid"); if(!alg||!kid||!policy_.algorithms.count(*alg))return fail("JWT algorithm is not allowlisted"); auto key=keys_.find(*kid); if(!key) { std::lock_guard<std::mutex> lock(refreshMutex_); lastRefresh_=0; } if(!key) { refreshJwks(nowSeconds,nullptr); key=keys_.find(*kid); } if(!key||key->alg!=*alg)return fail("JWT key is unknown or algorithm mismatched"); bool valid=false;
#if defined(NOQERI_HAS_OPENSSL)
    if(*alg=="HS256"&&key->kty=="oct")valid=verifyHmac(key->secret,compact.substr(0,second),*signature); else if(*alg=="RS256"&&key->kty=="RSA")valid=verifyRsa(*key,compact.substr(0,second),*signature);
#endif
    if(!valid)return fail("JWT signature verification failed");
    JwtClaims claims; claims.algorithm=*alg; claims.keyId=*kid;
    if(auto v=field(*payload,"sub"))claims.subject=*v;
    if(auto v=field(*payload,"iss"))claims.issuer=*v;
    if(auto v=field(*payload,"aud"))claims.audience=*v;
    if(auto v=number(*payload,"exp"))claims.expiresAt=*v;
    if(auto v=number(*payload,"nbf"))claims.notBefore=*v;
    if(claims.expiresAt&&nowSeconds>claims.expiresAt+policy_.clockSkewSeconds)return fail("JWT is expired");
    if(claims.notBefore&&nowSeconds+policy_.clockSkewSeconds<claims.notBefore)return fail("JWT is not active");
    if(!policy_.issuer.empty()&&claims.issuer!=policy_.issuer)return fail("JWT issuer mismatch");
    if(!policy_.audience.empty()&&claims.audience!=policy_.audience)return fail("JWT audience mismatch");
    return claims;
}
}
