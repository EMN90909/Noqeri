#include "noqeri/observability.hpp"
#include <atomic>
#include <cassert>
#include <thread>
int main(){std::atomic<int> attempts{0};noe::ops::JobQueue jobs(1,4);assert(jobs.submit([&](noe::web::Cancellation&){return ++attempts==2;},{3,std::chrono::milliseconds(1)}));while(jobs.pending())std::this_thread::yield();std::this_thread::sleep_for(std::chrono::milliseconds(10));assert(attempts==2);auto url=noe::ops::oauthAuthorizeUrl({"https://idp.example/authorize","client","https://app/callback"},"state","challenge");assert(url.find("code_challenge_method=S256")!=std::string::npos);assert(noe::ops::oauthStateMatches("abc","abc"));assert(!noe::ops::oauthStateMatches("abc","abd"));}
