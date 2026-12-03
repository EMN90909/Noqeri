#ifndef NOQERI_GRAPHICS_FASTPATH_H
#define NOQERI_GRAPHICS_FASTPATH_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Native, nonvolatile CPU framebuffer acceleration. All pointers are borrowed.
 * The owner must provide writable storage of at least pixel_count u32 values.
 * These functions MUST NOT be used on volatile/MMIO framebuffers. No JavaScript,
 * browser APIs or device drivers are involved. Negative errno-style results.
 */
int nq_graphics_clear_argb32(uint32_t *pixels, size_t pixel_count, uint32_t color);
/* Row pitch is in u32 pixels, not bytes. Only visible width is touched.
 * Pixel capacity includes padding and is checked before any writes.
 */
int nq_graphics_clear_rows_argb32(uint32_t *pixels, size_t pixel_capacity,
                                 size_t width, size_t height, size_t pitch,
                                 uint32_t color);
/* Hosted fallback framebuffer used when an application has not supplied a
 * platform surface. It is deterministic, process-owned ARGB32 storage and is
 * intentionally not MMIO. Kernels may override this symbol with their mapped
 * framebuffer provider when linking a freestanding image.
 */
uint32_t *nq_os_framebuffer_memory(void);
size_t nq_os_framebuffer_capacity(void);
/* Compiled CPU clear kernel and platform diagnostics (static strings).
 * These APIs do not probe GPU devices, so never imply actual hardware support.
 */
const char *nq_graphics_clear_backend(void); /* sse2, neon, scalar */
const char *nq_graphics_cpu_arch(void);
const char *nq_graphics_host_os(void);
#ifdef __cplusplus
}
#endif
#endif
