#include "noqeri/redis_streams.h"
#include <cerrno>
#include <cstdlib>
#include <iostream>
#define CHECK(value) do { if(!(value)){std::cerr<<"check failed: "<<#value<<'\n';return 1;} } while(false)
int main() {
  uint64_t remaining=0,retry=0; CHECK(nq_redis_rate_limit_allow(nullptr,"key",1,1000,&remaining,&retry)==-EINVAL);
  const char* portText=std::getenv("NOQERI_REDIS_PORT");
  if(!portText)return 0;
  const auto port=static_cast<uint16_t>(std::strtoul(portText,nullptr,10)); const char* password=std::getenv("NOQERI_REDIS_PASSWORD"); CHECK(password&&*password);
  auto* redis=nq_redis_streams_connect_auth("127.0.0.1",port,"default",password,2000,4096); CHECK(redis); const int result=nq_redis_rate_limit_allow(redis,"release-gate",10,1000,&remaining,&retry); CHECK(result==1); CHECK(remaining==9); nq_redis_streams_close(redis);
  auto* pool=nq_redis_pool_create("127.0.0.1",port,"default",password,2,2000,4096); CHECK(pool); auto* first=nq_redis_pool_acquire(pool,1000); CHECK(first); CHECK(nq_redis_pool_release(pool,first)==0); nq_redis_pool_destroy(pool); return 0;
}
