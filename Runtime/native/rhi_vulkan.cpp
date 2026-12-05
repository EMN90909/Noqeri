#include "noqeri/rhi_platform.h"
#include "noqeri/vulkan_render.h"
extern "C" int64_t nq_rhi_open(uint64_t backend,uint64_t w,uint64_t h,uint64_t cap,uint64_t vs,uint64_t fa,uint64_t fb){return backend==2?nq_vk_open(w,h,cap,vs,fa,fb):-1;}
extern "C" int64_t nq_rhi_draw(int64_t handle,const double* clip,uint64_t count,uint64_t split,uint32_t* pixels,uint64_t capacity){return nq_vk_draw(handle,clip,count,split,pixels,capacity);}
extern "C" int64_t nq_rhi_close(int64_t handle){return nq_vk_close(handle);}
