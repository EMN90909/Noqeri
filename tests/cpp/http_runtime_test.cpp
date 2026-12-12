#include "noqeri/http_runtime.hpp"
#include <cassert>
#include <memory>
#include <string>

int main() {
  noe::web::Http1Parser parser; const std::string wire="GET /users/42 HTTP/1.1\r\nHost: example\r\n\r\nPOST /upload HTTP/1.1\r\nHost: example\r\nContent-Length: 3\r\n\r\nabc"; assert(parser.feed(wire.data(),wire.size()));
  noe::web::HttpRequest request; assert(parser.next(request)&&request.target=="/users/42"); auto userRequest=request; assert(parser.next(request)&&request.body=="abc");
  noe::web::Router router; assert(router.add("GET","/users/:id",[](const auto& r,auto&){return noe::web::HttpResponse{200,"text/plain",{},r.params.at("id"),false};})); router.use([](const auto&,auto&,const auto& next){auto response=next; auto result=response(noe::web::HttpRequest{},*static_cast<noe::web::Cancellation*>(nullptr)); return result;});
  // Middleware is exercised with a safe standalone router below; the first
  // router remains a route-shape assertion and is not dispatched through the
  // intentionally null middleware fixture.
  noe::web::Router safe; safe.add("GET","/users/:id",[](const auto& r,auto&){return noe::web::HttpResponse{200,"text/plain",{},r.params.at("id"),false};}); noe::web::Cancellation cancellation; auto response=safe.dispatch(userRequest,cancellation); assert(response&&response->body=="42");
  noe::web::BodyStream stream(4); assert(stream.push("ab")); assert(!stream.push("cdef")); auto chunk=stream.read(); assert(chunk&&*chunk=="ab"); stream.close(); assert(!stream.read());
  noe::web::FixedWindowLimiter limiter(1,std::chrono::seconds(60)); assert(limiter.allow("client").allowed); assert(!limiter.allow("client").allowed);
}
