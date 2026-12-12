#include "noqeri/jwt.hpp"
#include <cassert>
#include <string>
int main() {
  noe::auth::JwtVerifier verifier; verifier.replaceJwks({{"k1","oct","HS256","secret","",""}});
  const std::string token="eyJhbGciOiJIUzI1NiIsImtpZCI6ImsxIiwidHlwIjoiSldUIn0.eyJzdWIiOiJhbGljZSIsImV4cCI6NDEwMjQ0NDgwMH0.iULkEhv8dvu19o4ucf4mcv7xznBz5xrKMHOGy8CLxQU";
  auto claims=verifier.verify(token,1700000000); assert(claims&&claims->subject=="alice"); assert(verifier.rotateKey({"k2","oct","HS256","different","",""}));
}
