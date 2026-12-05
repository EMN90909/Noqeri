#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* RHI platform ABI: backend 2 Vulkan, 3 D3D12, 4 Metal. Shader paths are
 * trusted build outputs in the selected platform's native source/binary form.
 * One synchronous flat/depth-tested offscreen frame; ARGB8888 readback.
 */
int64_t nq_rhi_open(uint64_t backend,uint64_t width,uint64_t height,uint64_t capacity,uint64_t vertex,uint64_t fragment_a,uint64_t fragment_b);
int64_t nq_rhi_draw(int64_t handle,const double* clip,uint64_t count,uint64_t split,uint32_t* pixels,uint64_t capacity);
int64_t nq_rhi_close(int64_t handle);
#ifdef __cplusplus
}
#endif
