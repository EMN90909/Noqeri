#include "noqeri/http_runtime.hpp"
#include <iostream>
#include <string>
#define CHECK(value) do { if(!(value)){std::cerr<<"check failed: "<<#value<<'\n';return 1;} } while(false)
int main() {
  noe::web::Http1Parser parser; const std::string wire="GET /users/42 HTTP/1.1\r\nHost: example\r\n\r\nPOST /upload HTTP/1.1\r\nHost: example\r\nContent-Length: 3\r\n\r\nabc"; CHECK(parser.feed(wire.data(),wire.size()));
  noe::web::HttpRequest request; CHECK(parser.next(request)); CHECK(request.target=="/users/42"); auto userRequest=request; CHECK(parser.next(request)); CHECK(request.body=="abc");
  noe::web::Router router; CHECK(router.add("GET","/users/:id",[](const auto& r,auto&){return noe::web::HttpResponse{200,"text/plain",{},r.params.at("id"),false};})); router.use([](const auto& request,auto& cancellation,const auto& next){auto response=next(request,cancellation);response.headers["x-middleware"]="active";return response;});
  noe::web::Cancellation cancellation; auto response=router.dispatch(userRequest,cancellation); CHECK(response); CHECK(response->body=="42"); CHECK(response->headers.at("x-middleware")=="active");
  noe::web::Http1Parser chunked; const std::string chunkWire="POST /upload HTTP/1.1\r\nHost: example\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\n5\r\npedia\r\n0\r\n\r\n"; CHECK(chunked.feed(chunkWire.data(),chunkWire.size())); CHECK(chunked.next(request)); CHECK(request.chunked); CHECK(request.body=="Wikipedia");
  noe::web::HttpRequest multipart; multipart.headers["content-type"]="multipart/form-data; boundary=abc"; multipart.body="--abc\r\nContent-Disposition: form-data; name=title\r\n\r\nhello\r\n--abc\r\nContent-Disposition: form-data; name=file\r\n\r\nbytes\r\n--abc--\r\n"; auto parts=noe::web::parseMultipart(multipart); CHECK(parts); CHECK(parts->size()==2); CHECK(parts->at(1).body=="bytes");
  noe::web::BodyStream stream(4); CHECK(stream.push("ab")); CHECK(!stream.push("cdef")); auto chunk=stream.read(); CHECK(chunk); CHECK(*chunk=="ab"); stream.close(); CHECK(!stream.read());
  noe::web::BodyStream upload(256); CHECK(upload.push("--abc\r\nContent-Disposition: form-data; name=f\r\n\r\nlarge")); CHECK(upload.push("-value\r\n--abc--\r\n")); upload.close(); std::string streamed; CHECK(noe::web::streamMultipart(upload,"multipart/form-data; boundary=abc",256,[](const auto& h){return h.count("content-disposition")==1;},[&](const char* p,std::size_t n){streamed.append(p,n);return true;})); CHECK(streamed=="large-value");
  noe::web::FixedWindowLimiter limiter(1,std::chrono::seconds(60)); CHECK(limiter.allow("client").allowed); CHECK(!limiter.allow("client").allowed); return 0;
}
