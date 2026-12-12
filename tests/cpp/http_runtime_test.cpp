#include "noqeri/http_runtime.hpp"
#include <cassert>
#include <memory>
#include <string>

int main() {
  noe::web::Http1Parser parser; const std::string wire="GET /users/42 HTTP/1.1\r\nHost: example\r\n\r\nPOST /upload HTTP/1.1\r\nHost: example\r\nContent-Length: 3\r\n\r\nabc"; assert(parser.feed(wire.data(),wire.size()));
  noe::web::HttpRequest request; assert(parser.next(request)&&request.target=="/users/42"); auto userRequest=request; assert(parser.next(request)&&request.body=="abc");
  noe::web::Router router; assert(router.add("GET","/users/:id",[](const auto& r,auto&){return noe::web::HttpResponse{200,"text/plain",{},r.params.at("id"),false};}));
  router.use([](const auto& request,auto& cancellation,const auto& next){
    auto response=next(request,cancellation); response.headers["x-middleware"]="active"; return response;
  });
  noe::web::Cancellation cancellation; auto response=router.dispatch(userRequest,cancellation); assert(response&&response->body=="42"&&response->headers.at("x-middleware")=="active");
  noe::web::Http1Parser chunked; const std::string chunkWire="POST /upload HTTP/1.1\r\nHost: example\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\n5\r\npedia\r\n0\r\n\r\n"; assert(chunked.feed(chunkWire.data(),chunkWire.size())); assert(chunked.next(request)&&request.chunked&&request.body=="Wikipedia");
  noe::web::HttpRequest multipart; multipart.headers["content-type"]="multipart/form-data; boundary=abc"; multipart.body="--abc\r\nContent-Disposition: form-data; name=title\r\n\r\nhello\r\n--abc\r\nContent-Disposition: form-data; name=file\r\n\r\nbytes\r\n--abc--\r\n"; auto parts=noe::web::parseMultipart(multipart); assert(parts&&parts->size()==2&&parts->at(1).body=="bytes");
  noe::web::BodyStream stream(4); assert(stream.push("ab")); assert(!stream.push("cdef")); auto chunk=stream.read(); assert(chunk&&*chunk=="ab"); stream.close(); assert(!stream.read());
  noe::web::BodyStream upload(256); assert(upload.push("--abc\r\nContent-Disposition: form-data; name=f\r\n\r\nlarge")); assert(upload.push("-value\r\n--abc--\r\n")); upload.close(); std::string streamed; assert(noe::web::streamMultipart(upload,"multipart/form-data; boundary=abc",256,[](const auto& h){return h.count("content-disposition")==1;},[&](const char* p,std::size_t n){streamed.append(p,n);return true;})); assert(streamed=="large-value");
  noe::web::FixedWindowLimiter limiter(1,std::chrono::seconds(60)); assert(limiter.allow("client").allowed); assert(!limiter.allow("client").allowed);
}
