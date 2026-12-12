#include "noqeri/jwt.hpp"
#include <cassert>
#include <string>
int main() {
  noe::auth::JwtVerifier verifier; verifier.replaceJwks({{"k1","oct","HS256","secret","",""}});
  const std::string token="eyJhbGciOiJIUzI1NiIsImtpZCI6ImsxIiwidHlwIjoiSldUIn0.eyJzdWIiOiJhbGljZSIsImV4cCI6NDEwMjQ0NDgwMH0.iULkEhv8dvu19o4ucf4mcv7xznBz5xrKMHOGy8CLxQU";
  auto claims=verifier.verify(token,1700000000); assert(claims&&claims->subject=="alice"); assert(verifier.rotateKey({"k2","oct","HS256","different","",""}));
  noe::auth::JwtPolicy policy; policy.jwksRefreshSeconds=1; policy.jwksStaleGraceSeconds=10; noe::auth::JwtVerifier remote(policy); int fetches=0; remote.setJwksFetcher([&](){++fetches; return std::optional<std::string>(R"({"keys":[{"kid":"k1","kty":"oct","alg":"HS256","k":"c2VjcmV0"}]})");}); auto remoteClaims=remote.verify(token,1700000000); assert(remoteClaims&&fetches==1); auto cached=remote.verify(token,1700000000); assert(cached&&fetches==1);
}
