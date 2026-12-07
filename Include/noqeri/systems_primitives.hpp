/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#ifndef NOQERI_SYSTEMS_PRIMITIVES_HPP
#define NOQERI_SYSTEMS_PRIMITIVES_HPP

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Formal memory orderings */
enum NqMemoryOrder {
    NQ_MEM_RELAXED = 0,
    NQ_MEM_CONSUME = 1,
    NQ_MEM_ACQUIRE = 2,
    NQ_MEM_RELEASE = 3,
    NQ_MEM_ACQ_REL = 4,
    NQ_MEM_SEQ_CST = 5
};

/* 1. Inline Assembly / Privileged / CPU Yield Primitives */
uint64_t nq_rdtsc(void);
void nq_cpu_pause(void);
void nq_cpu_yield(void);
void nq_wfe(void);
void nq_clwb(const void *ptr);

/* 2. Formal Memory Model, Atomics, Barriers & MMIO Volatile */
int64_t nq_atomic_load_i64(const volatile int64_t *ptr, int32_t order);
void nq_atomic_store_i64(volatile int64_t *ptr, int64_t val, int32_t order);
int64_t nq_atomic_fetch_add_i64(volatile int64_t *ptr, int64_t delta, int32_t order);
int32_t nq_atomic_cas_i64(volatile int64_t *ptr, int64_t *expected, int64_t desired, int32_t succ, int32_t fail);

void nq_fence(int32_t order);
void nq_mfence(void);
void nq_lfence(void);
void nq_sfence(void);

uint8_t nq_volatile_read_u8(const volatile uint8_t *ptr);
uint16_t nq_volatile_read_u16(const volatile uint16_t *ptr);
uint32_t nq_volatile_read_u32(const volatile uint32_t *ptr);
uint64_t nq_volatile_read_u64(const volatile uint64_t *ptr);
void nq_volatile_write_u8(volatile uint8_t *ptr, uint8_t val);
void nq_volatile_write_u16(volatile uint16_t *ptr, uint16_t val);
void nq_volatile_write_u32(volatile uint32_t *ptr, uint32_t val);
void nq_volatile_write_u64(volatile uint64_t *ptr, uint64_t val);

/* 3. Deterministic Arena Allocator & Endianness (no_std compatible) */
typedef struct NqArena {
    uint8_t *base;
    size_t capacity;
    size_t offset;
} NqArena;

void nq_arena_init(NqArena *arena, void *backing, size_t capacity);
void *nq_arena_alloc(NqArena *arena, size_t size, size_t align);
void nq_arena_reset(NqArena *arena);
size_t nq_arena_used(const NqArena *arena);

uint16_t nq_to_le16(uint16_t v);
uint32_t nq_to_le32(uint32_t v);
uint64_t nq_to_le64(uint64_t v);
uint16_t nq_to_be16(uint16_t v);
uint32_t nq_to_be32(uint32_t v);
uint64_t nq_to_be64(uint64_t v);

/* 4. Cache Prefetch, Non-Temporal Stores & Virtual Memory / Huge Pages */
void nq_prefetch_read(const void *ptr, int32_t locality);
void nq_prefetch_write(void *ptr, int32_t locality);
void nq_stream_store_u32(uint32_t *ptr, uint32_t val);
void nq_stream_store_u64(uint64_t *ptr, uint64_t val);

void *nq_vm_alloc(size_t bytes);
void *nq_vm_alloc_huge_2mb(size_t bytes);
int32_t nq_vm_protect_exec(void *ptr, size_t bytes);
int32_t nq_vm_free(void *ptr, size_t bytes);

/* 5. Branch & Pipeline Hints */
int32_t nq_likely(int32_t cond);
int32_t nq_unlikely(int32_t cond);
void nq_assume(int32_t cond);

#ifdef __cplusplus
}
#endif

#endif /* NOQERI_SYSTEMS_PRIMITIVES_HPP */
