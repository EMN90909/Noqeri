#include "noqeri/jwt.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <sstream>
#if defined(NOQERI_HAS_OPENSSL)
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rsa.h>
#include <openssl/bn.h>
#endif

namespace noe::auth {
namespace {
std::string b64url(std::string text) { for(char& c:text) { if(c=='-')c='+'; else if(c=='_')c='/'; } while(text.size()%4)text+='='; return text; }
std::optional<std::string> decode64(const std::string& input) {
    const auto value=b64url(input); std::string out; out.resize(value.size()*3/4+3); int val=0,bits=-8; std::size_t n=0;
    for(unsigned char c:value) { if(c=='=')break; const auto pos=std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/").find(c); if(pos==std::string::npos)return std::nullopt; val=(val<<6)|static_cast<int>(pos); bits+=6; if(bits>=0){out[n++]=static_cast<char>((val>>bits)&0xff);bits-=8;} }
    out.resize(n); return out;
}
std::optional<std::string> field(const std::string& json,const std::string& key) { const std::regex pattern("\\\""+key+"\\\"\\s*:\\s*\\\"([^\\\"]*)\\\""); std::smatch match; return std::regex_search(json,match,pattern)?std::optional<std::string>(match[1].str()):std::nullopt; }
std::optional<std::int64_t> number(const std::string& json,const std::string& key) { const std::regex pattern("\\\""+key+"\\\"\\s*:\\s*(-?[0-9]+)"); std::smatch match; if(!std::regex_search(json,match,pattern))return std::nullopt; try{return std::stoll(match[1].str());}catch(...){return std::nullopt;} }
bool equal(const std::string& a,const std::string& b) { if(a.size()!=b.size())return false; unsigned char diff=0; for(std::size_t i=0;i<a.size();++i)diff|=static_cast<unsigned char>(a[i]^b[i]); return diff==0; }
#if defined(NOQERI_HAS_OPENSSL)
bool verifyHmac(const std::string& key,const std::string& input,const std::string& signature) { unsigned char digest[EVP_MAX_MD_SIZE]; unsigned int len=0; HMAC(EVP_sha256(),key.data(),static_cast<int>(key.size()),reinterpret_cast<const unsigned char*>(input.data()),input.size(),digest,&len); return equal(std::string(reinterpret_cast<char*>(digest),len),signature); }
bool verifyRsa(const Jwk& key,const std::string& input,const std::string& signature) {
    auto n=decode64(key.n),e=decode64(key.e); if(!n||!e)return false; RSA* rsa=RSA_new(); BIGNUM* bnN=BN_bin2bn(reinterpret_cast<const unsigned char*>(n->data()),n->size(),nullptr); BIGNUM* bnE=BN_bin2bn(reinterpret_cast<const unsigned char*>(e->data()),e->size(),nullptr); if(!rsa||!bnN||!bnE){RSA_free(rsa);BN_free(bnN);BN_free(bnE);return false;} RSA_set0_key(rsa,bnN,bnE,nullptr); EVP_PKEY* pkey=EVP_PKEY_new(); if(!pkey||EVP_PKEY_assign_RSA(pkey,rsa)!=1){EVP_PKEY_free(pkey);RSA_free(rsa);return false;} EVP_MD_CTX* ctx=EVP_MD_CTX_new(); bool ok=ctx&&EVP_DigestVerifyInit(ctx,nullptr,EVP_sha256(),nullptr,pkey)==1&&EVP_DigestVerifyUpdate(ctx,input.data(),input.size())==1&&EVP_DigestVerifyFinal(ctx,reinterpret_cast<const unsigned char*>(signature.data()),signature.size())==1; EVP_MD_CTX_free(ctx);EVP_PKEY_free(pkey);return ok;
}
#endif
}
void JwksKeySet::replace(std::vector<Jwk> keys) { std::lock_guard<std::mutex> lock(mutex_); keys_.clear(); for(auto& key:keys)if(!key.kid.empty()&&!key.alg.empty())keys_[key.kid]=std::move(key); }
bool JwksKeySet::rotate(const Jwk& key) { if(key.kid.empty()||key.alg.empty())return false; std::lock_guard<std::mutex> lock(mutex_); keys_[key.kid]=key; return true; }
std::optional<Jwk> JwksKeySet::find(const std::string& kid) const { std::lock_guard<std::mutex> lock(mutex_); auto it=keys_.find(kid); return it==keys_.end()?std::nullopt:std::optional<Jwk>(it->second); }
std::optional<JwtClaims> JwtVerifier::verify(const std::string& compact,std::int64_t nowSeconds,std::string* error) const {
    auto fail=[&](const char* message)->std::optional<JwtClaims>{if(error)*error=message;return std::nullopt;}; const auto first=compact.find('.'),second=compact.find('.',first==std::string::npos?first:first+1); if(first==std::string::npos||second==std::string::npos||compact.find('.',second+1)!=std::string::npos)return fail("malformed JWT"); const auto header=decode64(compact.substr(0,first)),payload=decode64(compact.substr(first+1,second-first-1)),signature=decode64(compact.substr(second+1)); if(!header||!payload||!signature)return fail("invalid base64url JWT"); const auto alg=field(*header,"alg"),kid=field(*header,"kid"); if(!alg||!kid||!policy_.algorithms.count(*alg))return fail("JWT algorithm is not allowlisted"); const auto key=keys_.find(*kid); if(!key||key->alg!=*alg)return fail("JWT key is unknown or algorithm mismatched"); bool valid=false;
#if defined(NOQERI_HAS_OPENSSL)
    if(*alg=="HS256"&&key->kty=="oct")valid=verifyHmac(key->secret,compact.substr(0,second),*signature); else if(*alg=="RS256"&&key->kty=="RSA")valid=verifyRsa(*key,compact.substr(0,second),*signature);
#endif
    if(!valid)return fail("JWT signature verification failed"); JwtClaims claims; claims.algorithm=*alg;claims.keyId=*kid; if(auto v=field(*payload,"sub"))claims.subject=*v;if(auto v=field(*payload,"iss"))claims.issuer=*v;if(auto v=field(*payload,"aud"))claims.audience=*v;if(auto v=number(*payload,"exp"))claims.expiresAt=*v;if(auto v=number(*payload,"nbf"))claims.notBefore=*v; if(claims.expiresAt&&nowSeconds>claims.expiresAt+policy_.clockSkewSeconds)return fail("JWT is expired"); if(claims.notBefore&&nowSeconds+policy_.clockSkewSeconds<claims.notBefore)return fail("JWT is not active"); if(!policy_.issuer.empty()&&claims.issuer!=policy_.issuer)return fail("JWT issuer mismatch"); if(!policy_.audience.empty()&&claims.audience!=policy_.audience)return fail("JWT audience mismatch"); return claims;
}
}
