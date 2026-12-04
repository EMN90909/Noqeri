// SPDX-License-Identifier: MIT OR Apache-2.0
#include "leash_runtime.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif
#endif

namespace {
constexpr std::size_t kDefaultRegion = 64u * 1024u * 1024u;
constexpr std::size_t kMinimumAlignment = 64u;
constexpr std::size_t kInlineBytes = 256u;
constexpr std::size_t kPage = 4096u;

struct Chunk {
    Chunk *previous = nullptr;
    unsigned char *data = nullptr;
    std::size_t capacity = 0;
    std::size_t used = 0;
};

void *reserve(std::size_t bytes) {
#if defined(_WIN32)
    return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    void *memory = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return memory == MAP_FAILED ? nullptr : memory;
#endif
}

void release(void *memory, std::size_t bytes) noexcept {
    if (!memory) return;
#if defined(_WIN32)
    (void)bytes;
    VirtualFree(memory, 0, MEM_RELEASE);
#else
    munmap(memory, bytes);
#endif
}

std::size_t pageRound(std::size_t value) {
    if (value > std::numeric_limits<std::size_t>::max() - (kPage - 1u)) return 0;
    return (value + kPage - 1u) / kPage * kPage;
}

bool powerOfTwo(std::size_t value) { return value && (value & (value - 1u)) == 0; }

std::uintptr_t alignUp(std::uintptr_t value, std::size_t alignment) {
    const auto mask = static_cast<std::uintptr_t>(alignment - 1u);
    if (value > std::numeric_limits<std::uintptr_t>::max() - mask) return 0;
    return (value + mask) & ~mask;
}
} // namespace

struct nq_leash_arena {
    std::size_t region = kDefaultRegion;
    Chunk *head = nullptr;
    std::size_t used = 0;
    std::size_t regions = 0;
    // Most short-lived metadata and small records fit here. It avoids a page
    // mapping for the common small-arena case while preserving bump/reset
    // semantics and 64-byte alignment.
    alignas(64) unsigned char inlineStorage[kInlineBytes]{};
    Chunk inlineChunk{};
    nq_leash_arena() noexcept {
        inlineChunk.data=inlineStorage;
        inlineChunk.capacity=sizeof(inlineStorage);
    }
};

struct nq_leash_lane {
    unsigned core = 0;
    nq_leash_arena *arena = nullptr;
};

extern "C" nq_leash_arena *nq_leash_arena_create(std::size_t region_bytes) {
    auto *arena = new (std::nothrow) nq_leash_arena();
    if (!arena) return nullptr;
    arena->region = pageRound(std::max(region_bytes, kPage));
    if (!arena->region) { delete arena; return nullptr; }
    return arena;
}

extern "C" void *nq_leash_arena_alloc(nq_leash_arena *arena, std::size_t bytes, std::size_t alignment) {
    if (!arena || !bytes) return nullptr;
    alignment = std::max(alignment, kMinimumAlignment);
    if (!powerOfTwo(alignment) || alignment > 4096u) return nullptr;
    if(!arena->head){
        const auto address=alignUp(reinterpret_cast<std::uintptr_t>(arena->inlineStorage),alignment);
        if (!address) return nullptr;
        const auto padding=static_cast<std::size_t>(address-reinterpret_cast<std::uintptr_t>(arena->inlineStorage));
        if(padding<=sizeof(arena->inlineStorage)&&bytes<=sizeof(arena->inlineStorage)-padding){
            arena->head=&arena->inlineChunk;
            arena->inlineChunk.used=padding+bytes;
            arena->used=padding+bytes;
            arena->regions=1;
            return reinterpret_cast<void *>(address);
        }
    }
    auto *chunk = arena->head;
    auto fits = [&](Chunk *candidate) {
        if (!candidate) return false;
        const auto address = alignUp(reinterpret_cast<std::uintptr_t>(candidate->data + candidate->used), alignment);
        if (!address) return false;
        const auto padding = static_cast<std::size_t>(address - reinterpret_cast<std::uintptr_t>(candidate->data + candidate->used));
        return padding <= candidate->capacity - candidate->used && bytes <= candidate->capacity - candidate->used - padding;
    };
    if (!fits(chunk)) {
        if (bytes > std::numeric_limits<std::size_t>::max() - alignment) return nullptr;
        const auto required = pageRound(bytes + alignment);
        if (!required) return nullptr;
        const auto capacity = std::max(arena->region, required);
        auto *memory = static_cast<unsigned char *>(reserve(capacity));
        if (!memory) return nullptr;
        auto *fresh = new (std::nothrow) Chunk{arena->head, memory, capacity, 0};
        if (!fresh) { release(memory, capacity); return nullptr; }
        arena->head = fresh;
        chunk = fresh;
        ++arena->regions;
    }
    const auto address = alignUp(reinterpret_cast<std::uintptr_t>(chunk->data + chunk->used), alignment);
    if (!address) return nullptr;
    const auto padding = static_cast<std::size_t>(address - reinterpret_cast<std::uintptr_t>(chunk->data + chunk->used));
    chunk->used += padding + bytes;
    arena->used += padding + bytes;
    return reinterpret_cast<void *>(address);
}

extern "C" nq_leash_mark nq_leash_arena_mark(const nq_leash_arena *arena) {
    return arena ? nq_leash_mark{arena->head, arena->head ? arena->head->used : 0} : nq_leash_mark{nullptr, 0};
}

extern "C" int nq_leash_arena_rewind(nq_leash_arena *arena, nq_leash_mark mark) {
    if (!arena) return -1;
    if (!mark.chunk) { nq_leash_arena_reset(arena); return 0; }
    auto *target = static_cast<Chunk *>(mark.chunk);
    bool found = false;
    for (auto *chunk = arena->head; chunk; chunk = chunk->previous) if (chunk == target) { found = true; break; }
    if (!found || mark.used > target->used) return -1;
    while (arena->head != target) {
        auto *old = arena->head;
        if(old==&arena->inlineChunk)return -1;
        arena->head = old->previous;
        arena->used -= old->used;
        release(old->data, old->capacity);
        delete old;
        --arena->regions;
    }
    arena->used -= target->used - mark.used;
    target->used = mark.used;
    return 0;
}

extern "C" void nq_leash_arena_reset(nq_leash_arena *arena) {
    if (!arena) return;
    while (arena->head) {
        auto *old = arena->head;
        arena->head = old->previous;
        if(old==&arena->inlineChunk){
            old->used=0;
            continue;
        }
        release(old->data, old->capacity);
        delete old;
    }
    arena->used = 0;
    arena->regions = 0;
}

extern "C" void nq_leash_arena_destroy(nq_leash_arena *arena) {
    if (!arena) return;
    nq_leash_arena_reset(arena);
    delete arena;
}

extern "C" std::size_t nq_leash_arena_used(const nq_leash_arena *arena) { return arena ? arena->used : 0; }
extern "C" std::size_t nq_leash_arena_regions(const nq_leash_arena *arena) { return arena ? arena->regions : 0; }

extern "C" int nq_leash_arena_snapshot(const nq_leash_arena *arena, void *dst, std::size_t *inout_bytes) {
    if (!arena || !inout_bytes) return -1;
    if (*inout_bytes < arena->used || (!dst && arena->used)) { *inout_bytes = arena->used; return -2; }
    std::vector<const Chunk *> chunks;
    for (auto *chunk = arena->head; chunk; chunk = chunk->previous) chunks.push_back(chunk);
    auto *out = static_cast<unsigned char *>(dst);
    for (auto it = chunks.rbegin(); it != chunks.rend(); ++it) {
        std::memcpy(out, (*it)->data, (*it)->used);
        out += (*it)->used;
    }
    *inout_bytes = arena->used;
    return 0;
}

extern "C" int nq_leash_pin_current_thread(unsigned core_id) {
#if defined(_WIN32)
    if (core_id >= sizeof(DWORD_PTR) * 8u) return -1;
    const auto result = SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1) << core_id);
    return result ? 0 : -1;
#elif defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (core_id >= CPU_SETSIZE) return -1;
    CPU_SET(core_id, &set);
#if defined(__ANDROID__)
    return sched_setaffinity(0, sizeof(set), &set) == 0 ? 0 : -1;
#else
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0 ? 0 : -1;
#endif
#else
    (void)core_id;
    return -2;
#endif
}

extern "C" nq_leash_lane *nq_leash_lane_create(unsigned core_id, nq_leash_arena *arena) {
    if (!arena) return nullptr;
    auto *lane = new (std::nothrow) nq_leash_lane{core_id, arena};
    if (!lane) return nullptr;
    const int status = nq_leash_pin_current_thread(core_id);
    if (status < 0 && status != -2) { delete lane; return nullptr; }
    return lane;
}

extern "C" void nq_leash_lane_destroy(nq_leash_lane *lane) { delete lane; }
extern "C" nq_leash_arena *nq_leash_lane_arena(nq_leash_lane *lane) { return lane ? lane->arena : nullptr; }

extern "C" int nq_leash_async_read(int fd, std::uint64_t offset, void *buffer, std::size_t bytes,
                                      nq_leash_read_callback callback, void *context) {
    if (fd < 0 || (!buffer && bytes)) return -1;
#if defined(_WIN32)
    using ReadResult = long long;
#else
    using ReadResult = ssize_t;
#endif
    if (bytes > static_cast<std::size_t>(std::numeric_limits<ReadResult>::max())) return -1;
    ReadResult result = -1;
#if defined(_WIN32)
    (void)offset;
    result = -1;
    errno = ENOTSUP;
#else
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) {
        if (callback) callback(EOVERFLOW, 0, context);
        return EOVERFLOW;
    }
    result = pread(fd, buffer, bytes, static_cast<off_t>(offset));
#endif
    const int status = result < 0 ? errno : 0;
    if (callback) callback(status, result < 0 ? 0u : static_cast<std::size_t>(result), context);
    return status;
}
