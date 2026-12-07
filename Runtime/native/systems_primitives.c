/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#define _GNU_SOURCE
#include "noqeri/systems_primitives.hpp"

#if !defined(NOQERI_FREESTANDING) && (defined(__linux__) || defined(__APPLE__) || defined(__unix__))
#include <sys/mman.h>
#define NQ_HAS_POSIX_VM 1
#endif

static int to_gcc_order(int32_t order) {
    switch (order) {
        case NQ_MEM_RELAXED: return __ATOMIC_RELAXED;
        case NQ_MEM_CONSUME: return __ATOMIC_CONSUME;
        case NQ_MEM_ACQUIRE: return __ATOMIC_ACQUIRE;
        case NQ_MEM_RELEASE: return __ATOMIC_RELEASE;
        case NQ_MEM_ACQ_REL: return __ATOMIC_ACQ_REL;
        default: return __ATOMIC_SEQ_CST;
    }
}

uint64_t nq_rdtsc(void) {
#if defined(__x86_64__) || defined(_M_X64)
    uint32_t lo = 0, hi = 0;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
#elif defined(__aarch64__)
    uint64_t cnt = 0;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(cnt));
    return cnt;
#elif defined(__riscv)
    uint64_t cyc = 0;
    __asm__ volatile("rdcycle %0" : "=r"(cyc));
    return cyc;
#else
    return 0;
#endif
}

void nq_cpu_pause(void) {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#elif defined(__riscv)
    __asm__ volatile("nop" ::: "memory");
#endif
}

void nq_cpu_yield(void) { nq_cpu_pause(); }

void nq_wfe(void) {
#if defined(__aarch64__)
    __asm__ volatile("wfe" ::: "memory");
#else
    nq_cpu_pause();
#endif
}

void nq_clwb(const void *ptr) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("clflush (%0)" :: "r"(ptr) : "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dc cvac, %0" :: "r"(ptr) : "memory");
#else
    (void)ptr;
#endif
}

int64_t nq_atomic_load_i64(const volatile int64_t *ptr, int32_t order) {
    return __atomic_load_n((const int64_t *)ptr, to_gcc_order(order));
}

void nq_atomic_store_i64(volatile int64_t *ptr, int64_t val, int32_t order) {
    __atomic_store_n((int64_t *)ptr, val, to_gcc_order(order));
}

int64_t nq_atomic_fetch_add_i64(volatile int64_t *ptr, int64_t delta, int32_t order) {
    return __atomic_fetch_add((int64_t *)ptr, delta, to_gcc_order(order));
}

int32_t nq_atomic_cas_i64(volatile int64_t *ptr, int64_t *expected, int64_t desired, int32_t succ, int32_t fail) {
    return __atomic_compare_exchange_n((int64_t *)ptr, expected, desired, 0, to_gcc_order(succ), to_gcc_order(fail)) ? 1 : 0;
}

void nq_fence(int32_t order) { __atomic_thread_fence(to_gcc_order(order)); }
void nq_mfence(void) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("mfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dmb sy" ::: "memory");
#elif defined(__riscv)
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
void nq_lfence(void) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("lfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dsb ld" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
#endif
}
void nq_sfence(void) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("sfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dsb st" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_RELEASE);
#endif
}

uint8_t nq_volatile_read_u8(const volatile uint8_t *ptr) { return *ptr; }
uint16_t nq_volatile_read_u16(const volatile uint16_t *ptr) { return *ptr; }
uint32_t nq_volatile_read_u32(const volatile uint32_t *ptr) { return *ptr; }
uint64_t nq_volatile_read_u64(const volatile uint64_t *ptr) { return *ptr; }
void nq_volatile_write_u8(volatile uint8_t *ptr, uint8_t val) { *ptr = val; }
void nq_volatile_write_u16(volatile uint16_t *ptr, uint16_t val) { *ptr = val; }
void nq_volatile_write_u32(volatile uint32_t *ptr, uint32_t val) { *ptr = val; }
void nq_volatile_write_u64(volatile uint64_t *ptr, uint64_t val) { *ptr = val; }

void nq_arena_init(NqArena *arena, void *backing, size_t capacity) {
    if (!arena) return;
    arena->base = (uint8_t *)backing;
    arena->capacity = capacity;
    arena->offset = 0;
}

void *nq_arena_alloc(NqArena *arena, size_t size, size_t align) {
    if (!arena || !arena->base) return NULL;
    if (align == 0 || (align & (align - 1)) != 0) align = sizeof(void *);
    uintptr_t cur = (uintptr_t)(arena->base + arena->offset);
    uintptr_t aligned = (cur + (align - 1)) & ~(uintptr_t)(align - 1);
    size_t pad = (size_t)(aligned - cur);
    if (pad > arena->capacity - arena->offset || size > arena->capacity - arena->offset - pad) return NULL;
    arena->offset += pad + size;
    return (void *)aligned;
}

void nq_arena_reset(NqArena *arena) {
    if (arena) arena->offset = 0;
}

size_t nq_arena_used(const NqArena *arena) {
    return arena ? arena->offset : 0;
}

static uint16_t bswap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }
static uint32_t bswap32(uint32_t v) { return __builtin_bswap32(v); }
static uint64_t bswap64(uint64_t v) { return __builtin_bswap64(v); }

uint16_t nq_to_le16(uint16_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return bswap16(v);
#else
    return v;
#endif
}
uint32_t nq_to_le32(uint32_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return bswap32(v);
#else
    return v;
#endif
}
uint64_t nq_to_le64(uint64_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return bswap64(v);
#else
    return v;
#endif
}
uint16_t nq_to_be16(uint16_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return bswap16(v);
#endif
}
uint32_t nq_to_be32(uint32_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return bswap32(v);
#endif
}
uint64_t nq_to_be64(uint64_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return bswap64(v);
#endif
}

void nq_prefetch_read(const void *ptr, int32_t locality) {
    if (locality < 0) locality = 0;
    if (locality > 3) locality = 3;
    switch (locality) {
        case 0: __builtin_prefetch(ptr, 0, 0); break;
        case 1: __builtin_prefetch(ptr, 0, 1); break;
        case 2: __builtin_prefetch(ptr, 0, 2); break;
        default: __builtin_prefetch(ptr, 0, 3); break;
    }
}

void nq_prefetch_write(void *ptr, int32_t locality) {
    if (locality < 0) locality = 0;
    if (locality > 3) locality = 3;
    switch (locality) {
        case 0: __builtin_prefetch(ptr, 1, 0); break;
        case 1: __builtin_prefetch(ptr, 1, 1); break;
        case 2: __builtin_prefetch(ptr, 1, 2); break;
        default: __builtin_prefetch(ptr, 1, 3); break;
    }
}

void nq_stream_store_u32(uint32_t *ptr, uint32_t val) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("movntil %1, (%0)" :: "r"(ptr), "r"(val) : "memory");
#else
    *ptr = val;
#endif
}

void nq_stream_store_u64(uint64_t *ptr, uint64_t val) {
#if defined(__x86_64__) || defined(_M_X64)
    __asm__ volatile("movntiq %1, (%0)" :: "r"(ptr), "r"(val) : "memory");
#else
    *ptr = val;
#endif
}

void *nq_vm_alloc(size_t bytes) {
#ifdef NQ_HAS_POSIX_VM
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? NULL : p;
#else
    (void)bytes;
    return NULL;
#endif
}

void *nq_vm_alloc_huge_2mb(size_t bytes) {
#ifdef NQ_HAS_POSIX_VM
#ifdef MAP_HUGETLB
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0);
    if (p != MAP_FAILED) return p;
#endif
    return nq_vm_alloc(bytes);
#else
    (void)bytes;
    return NULL;
#endif
}

int32_t nq_vm_protect_exec(void *ptr, size_t bytes) {
#ifdef NQ_HAS_POSIX_VM
    return mprotect(ptr, bytes, PROT_READ | PROT_EXEC) == 0 ? 0 : -1;
#else
    (void)ptr; (void)bytes;
    return -1;
#endif
}

int32_t nq_vm_free(void *ptr, size_t bytes) {
#ifdef NQ_HAS_POSIX_VM
    return munmap(ptr, bytes) == 0 ? 0 : -1;
#else
    (void)ptr; (void)bytes;
    return -1;
#endif
}

int32_t nq_likely(int32_t cond) { return __builtin_expect(cond != 0, 1); }
int32_t nq_unlikely(int32_t cond) { return __builtin_expect(cond != 0, 0); }
void nq_assume(int32_t cond) {
    if (!cond) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_unreachable();
#endif
    }
}
