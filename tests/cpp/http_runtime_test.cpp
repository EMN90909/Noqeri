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
  // Complete oversized headers used to skip the configured limit. All
  // framing ambiguities must poison the parser, not be dispatched as requests.
  const std::vector<std::string> rejected={
    "GET / HTTP/1.1\r\n\r\n",
    "GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n",
    "GET / HTTP/1.1\r\nHost: a, b\r\n\r\n",
    "GET\t/ HTTP/1.1\r\nHost: a\r\n\r\n",
    "GET / HTTP/1.1\r\nHost : a\r\n\r\n",
    "GET / HTTP/1.1\r\nHost: a\nX-Test: b\r\n\r\n",
    "GET / HTTP/1.1\r\nHost: a\r\nX: a\rb\r\n\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 18446744073709551616\r\n\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: chunked\r\n\r\n",
    "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffff\r\n",
    "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX-Trailer: x\r\n\r\n"
  };
  for(const auto& bad:rejected){
      noe::web::Http1Parser strict; CHECK(strict.feed(bad.data(),bad.size()));
      CHECK(!strict.next(request)); CHECK(strict.failed()); CHECK(!strict.next(request)); CHECK(!strict.feed("x",1));
  }
  noe::web::RequestLimits limits;limits.maxHeaderBytes=24;
  noe::web::Http1Parser bounded(limits);const std::string oversized="GET / HTTP/1.1\r\nHost: example\r\n\r\n";
  CHECK(bounded.feed(oversized.data(),oversized.size()));CHECK(!bounded.next(request));CHECK(bounded.failed());
  noe::web::Http1Parser split;
  for(const char c:chunkWire){CHECK(split.feed(&c,1));}
  CHECK(split.next(request));CHECK(request.body=="Wikipedia");
  noe::web::Http1Parser precedence;const std::string mixed="GET / HTTP/1.1\r\nHost: x\r\nConnection: close, keep-alive\r\n\r\n";
  CHECK(precedence.feed(mixed.data(),mixed.size()));CHECK(precedence.next(request));CHECK(!request.keepAlive);
  noe::web::HttpRequest multipart; multipart.headers["content-type"]="multipart/form-data; boundary=abc"; multipart.body="--abc\r\nContent-Disposition: form-data; name=title\r\n\r\nhello\r\n--abc\r\nContent-Disposition: form-data; name=file\r\n\r\nbytes\r\n--abc--\r\n"; auto parts=noe::web::parseMultipart(multipart); CHECK(parts); CHECK(parts->size()==2); CHECK(parts->at(1).body=="bytes");
  noe::web::BodyStream stream(4); CHECK(stream.push("ab")); CHECK(!stream.push("cdef")); auto chunk=stream.read(); CHECK(chunk); CHECK(*chunk=="ab"); stream.close(); CHECK(!stream.read());
  noe::web::BodyStream upload(256); CHECK(upload.push("--abc\r\nContent-Disposition: form-data; name=f\r\n\r\nlarge")); CHECK(upload.push("-value\r\n--abc--\r\n")); upload.close(); std::string streamed; CHECK(noe::web::streamMultipart(upload,"multipart/form-data; boundary=abc",256,[](const auto& h){return h.count("content-disposition")==1;},[&](const char* p,std::size_t n){streamed.append(p,n);return true;})); CHECK(streamed=="large-value");
  noe::web::FixedWindowLimiter limiter(1,std::chrono::seconds(60)); CHECK(limiter.allow("client").allowed); CHECK(!limiter.allow("client").allowed); return 0;
}
