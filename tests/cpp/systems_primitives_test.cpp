// SPDX-License-Identifier: MIT OR Apache-2.0
#include "noqeri/systems_primitives.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>

int main() {
    // 1. Inline asm / pause / cache flush
    (void)nq_rdtsc();
    nq_cpu_pause();
    nq_cpu_yield();
    uint64_t cache_line[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    nq_clwb(&cache_line[0]);

    // 2. Formal memory model: atomics, fences, MMIO volatile
    volatile int64_t atomic_val = 10;
    nq_atomic_store_i64(&atomic_val, 42, NQ_MEM_RELEASE);
    assert(nq_atomic_load_i64(&atomic_val, NQ_MEM_ACQUIRE) == 42);
    assert(nq_atomic_fetch_add_i64(&atomic_val, 8, NQ_MEM_ACQ_REL) == 42);
    int64_t exp = 50;
    assert(nq_atomic_cas_i64(&atomic_val, &exp, 99, NQ_MEM_SEQ_CST, NQ_MEM_RELAXED) == 1);
    assert(atomic_val == 99);
    nq_fence(NQ_MEM_SEQ_CST);
    nq_mfence();
    nq_lfence();
    nq_sfence();

    volatile uint32_t mmio_reg = 0;
    nq_volatile_write_u32(&mmio_reg, 0xCAFEBABEu);
    assert(nq_volatile_read_u32(&mmio_reg) == 0xCAFEBABEu);

    // 3. Deterministic Arena Allocator & Endianness
    uint8_t backing[1024];
    NqArena arena{};
    nq_arena_init(&arena, backing, sizeof(backing));
    void *p1 = nq_arena_alloc(&arena, 128, 64);
    assert(p1 != nullptr && (reinterpret_cast<uintptr_t>(p1) % 64) == 0);
    assert(nq_arena_used(&arena) >= 128);
    nq_arena_reset(&arena);
    assert(nq_arena_used(&arena) == 0);

    assert(nq_to_be32(0x12345678u) == 0x78563412u || nq_to_be32(0x12345678u) == 0x12345678u);
    assert(nq_to_le64(42) == 42);

    // 4. Prefetch, Non-Temporal Store & Virtual Memory
    nq_prefetch_read(&cache_line[0], 3);
    nq_prefetch_write(&cache_line[0], 3);
    alignas(16) uint64_t nt_target = 0;
    nq_stream_store_u64(&nt_target, 0x1122334455667788ull);
    nq_sfence();
    assert(nt_target == 0x1122334455667788ull);

    void *vm = nq_vm_alloc(4096);
    assert(vm != nullptr);
    assert(nq_vm_protect_exec(vm, 4096) == 0);
    assert(nq_vm_free(vm, 4096) == 0);

    // 5. Branch hints
    assert(nq_likely(1) == 1 && nq_unlikely(0) == 0);
    nq_assume(1);

    std::cout << "SYSTEMS_PRIMITIVES_OK\n";
    return 0;
}
