// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef NOQERI_LEASH_RUNTIME_H
#define NOQERI_LEASH_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nq_leash_arena nq_leash_arena;
typedef struct nq_leash_lane nq_leash_lane;

typedef struct nq_leash_mark {
    void *chunk;
    size_t used;
} nq_leash_mark;

typedef void (*nq_leash_read_callback)(int status, size_t bytes, void *context);

/* A zero-GC, bump-pointer arena. The returned storage is at least 64-byte
 * aligned and remains valid until rewind/reset/destroy. */
nq_leash_arena *nq_leash_arena_create(size_t region_bytes);
void *nq_leash_arena_alloc(nq_leash_arena *arena, size_t bytes, size_t alignment);
nq_leash_mark nq_leash_arena_mark(const nq_leash_arena *arena);
int nq_leash_arena_rewind(nq_leash_arena *arena, nq_leash_mark mark);
void nq_leash_arena_reset(nq_leash_arena *arena);
void nq_leash_arena_destroy(nq_leash_arena *arena);
size_t nq_leash_arena_used(const nq_leash_arena *arena);
size_t nq_leash_arena_regions(const nq_leash_arena *arena);

/* Copies the live arena bytes in allocation order. Passing dst=NULL reports
 * the required size. Alignment gaps are preserved, so pointers represented
 * as offsets remain stable inside a snapshot. */
int nq_leash_arena_snapshot(const nq_leash_arena *arena, void *dst, size_t *inout_bytes);

/* Pin only the calling thread. Unsupported hosts return -2; invalid core IDs
 * return -1. No hidden worker thread or scheduler is created. */
int nq_leash_pin_current_thread(unsigned core_id);
nq_leash_lane *nq_leash_lane_create(unsigned core_id, nq_leash_arena *arena);
void nq_leash_lane_destroy(nq_leash_lane *lane);
nq_leash_arena *nq_leash_lane_arena(nq_leash_lane *lane);

/* Bounded positioned read. Linux uses pread; other hosts use the same checked
 * synchronous fallback until their native IOCP/io_uring adapter is enabled.
 * The callback is invoked exactly once before returning. */
int nq_leash_async_read(int fd, uint64_t offset, void *buffer, size_t bytes,
                        nq_leash_read_callback callback, void *context);

#ifdef __cplusplus
}
#endif

#endif
