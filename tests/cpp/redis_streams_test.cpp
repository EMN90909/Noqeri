#include "noqeri/redis_streams.h"
#include <cassert>
#include <cerrno>
int main() {
  uint64_t remaining=0,retry=0;
  assert(nq_redis_rate_limit_allow(nullptr,"key",1,1000,&remaining,&retry)==-EINVAL);
  auto* redis=nq_redis_streams_connect("127.0.0.1",1,1,4096);
  if(redis) { const int result=nq_redis_rate_limit_allow(redis,"release-gate",10,1000,&remaining,&retry); assert(result<0||result==0||result==1); nq_redis_streams_close(redis); }
}
