#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace noe::auth {

struct Jwk {
    std::string kid;
    std::string kty="oct";
    std::string alg="HS256";
    // For oct keys this is the raw secret. RSA JWKs use base64url n/e.
    std::string secret;
    std::string n;
    std::string e;
};
struct JwtClaims {
    std::string subject,issuer,audience,keyId,algorithm;
    std::int64_t expiresAt=0,notBefore=0;
    std::unordered_map<std::string,std::string> values;
};
struct JwtPolicy {
    std::unordered_set<std::string> algorithms{"RS256","HS256"};
    std::string issuer;
    std::string audience;
    std::int64_t clockSkewSeconds=30;
};

class JwksKeySet {
public:
    void replace(std::vector<Jwk> keys);
    bool rotate(const Jwk& key);
    std::optional<Jwk> find(const std::string& kid) const;
private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string,Jwk> keys_;
};

class JwtVerifier {
public:
    explicit JwtVerifier(JwtPolicy policy={}):policy_(std::move(policy)){}
    void replaceJwks(std::vector<Jwk> keys) { keys_.replace(std::move(keys)); }
    bool rotateKey(const Jwk& key) { return keys_.rotate(key); }
    std::optional<JwtClaims> verify(const std::string& compact,std::int64_t nowSeconds,std::string* error=nullptr) const;
private:
    JwtPolicy policy_; JwksKeySet keys_;
};

} // namespace noe::auth
