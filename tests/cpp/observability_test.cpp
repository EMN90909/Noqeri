#include "noqeri/observability.hpp"
#include <atomic>
#include <cassert>
#include <thread>
#include <filesystem>
int main(){std::atomic<int> attempts{0};noe::ops::JobQueue jobs(1,4);assert(jobs.submit([&](noe::web::Cancellation&){return ++attempts==2;},{3,std::chrono::milliseconds(1)}));while(jobs.pending())std::this_thread::yield();std::this_thread::sleep_for(std::chrono::milliseconds(10));assert(attempts==2);auto url=noe::ops::oauthAuthorizeUrl({"https://idp.example/authorize","client","https://app/callback"},"state","challenge");assert(url.find("code_challenge_method=S256")!=std::string::npos);assert(noe::ops::oauthStateMatches("abc","abc"));assert(!noe::ops::oauthStateMatches("abc","abd"));
  const auto dir=std::filesystem::temp_directory_path()/"noqeri-durable-jobs-test"; std::filesystem::remove_all(dir); noe::ops::DurableJobQueue durable(dir); assert(durable.enqueue({"j1","email","payload","",3,0,0,0,false})); auto claimed=durable.claim("worker",10,5); assert(claimed&&claimed->attempts==1); assert(durable.recover(16)==1); auto claimedAgain=durable.claim("worker2",16,5); assert(claimedAgain); assert(durable.complete("j1",true,16)); noe::ops::DurableJobQueue reopened(dir); assert(reopened.pending().empty());
  std::string endpoint,body; noe::ops::OtlpExporter exporter("http://collector/v1/traces",[&](const std::string& e,const std::string& b){endpoint=e;body=b;return true;}); assert(exporter.exportSpan("trace","span","request",1,2,false,{{"http.method","GET"}})); assert(exporter.exported()==1&&endpoint.find("/v1/traces")!=std::string::npos&&body.find("resourceSpans")!=std::string::npos); std::filesystem::remove_all(dir);
}
