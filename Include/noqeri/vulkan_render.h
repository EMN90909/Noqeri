#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Offscreen persistent Vulkan device/target. Trusted SPIR-V files only.
 * Handles are process-local. Draw joins the queue and writes ARGB8888 pixels
 * only after successful completion. No implicit software fallback.
 */
int64_t nq_vk_open(uint64_t width,uint64_t height,uint64_t max_vertices,uint64_t vertex_path,uint64_t fragment_a_path,uint64_t fragment_b_path);
int64_t nq_vk_draw(int64_t handle,const double* clip_xyzw,uint64_t vertices,uint64_t split,uint32_t* pixels,uint64_t capacity);
int64_t nq_vk_device_type(int64_t handle);
int64_t nq_vk_close(int64_t handle);
int64_t nq_vk_texture_open(uint64_t width,uint64_t height,uint64_t max_vertices,uint64_t tw,uint64_t th,uint64_t vertex_path,uint64_t fragment_path);
int64_t nq_vk_texture_draw(int64_t handle,const double* clip_uv,uint64_t vertices,const uint32_t* texture,uint64_t texture_capacity,uint32_t* pixels,uint64_t capacity);
int64_t nq_vk_instance_open(uint64_t w,uint64_t h,uint64_t max_vertices,uint64_t max_instances,uint64_t vertex_path,uint64_t fragment_path);
int64_t nq_vk_instance_draw(int64_t handle,const double* clip,uint64_t vertices,const double* offsets,uint64_t instances,uint32_t* pixels,uint64_t capacity);
/* Trusted vec4 compute SPIR-V, fixed workgroup size 64, storage bindings 0/1. */
int64_t nq_vk_compute_vec4(int64_t handle,uint64_t shader_path,const double* input,uint64_t elements,double* output);
uint64_t nq_vk_clock_ns(void);
/* Optional SDL2 Vulkan presentation, call on the window-owning main thread. */
int64_t nq_vk_window_open(uint64_t w,uint64_t h,uint64_t cap,uint64_t vertex,uint64_t fragment_a,uint64_t fragment_b,uint64_t title);
/* Persistent allocated Vulkan memory (excludes driver and swapchain allocations). */
int64_t nq_vk_memory_bytes(int64_t handle);
int64_t nq_vk_texture_uploads(int64_t handle);
#ifdef __cplusplus
}
#endif
