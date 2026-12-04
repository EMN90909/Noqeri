// SPDX-License-Identifier: MIT OR Apache-2.0
#include "leash_runtime.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#if !defined(_WIN32)
#include <fcntl.h>
#include <cstdlib>
#include <unistd.h>
#endif

namespace {
void readDone(int status, std::size_t bytes, void *context) {
    auto *result = static_cast<std::size_t *>(context);
    assert(status == 0);
    *result = bytes;
}
}

int main() {
    auto *arena = nq_leash_arena_create(4096);
    assert(arena);
    for (std::size_t i = 1; i <= 10000; ++i) {
        auto *ptr = static_cast<unsigned char *>(nq_leash_arena_alloc(arena, i % 97 + 1, 64));
        assert(ptr && reinterpret_cast<std::uintptr_t>(ptr) % 64 == 0);
    }
    const auto mark = nq_leash_arena_mark(arena);
    assert(nq_leash_arena_alloc(arena, 128, 64));
    const auto before = nq_leash_arena_used(arena);
    assert(nq_leash_arena_rewind(arena, mark) == 0);
    assert(nq_leash_arena_used(arena) < before);
    nq_leash_mark forged = mark;
    forged.used = nq_leash_arena_used(arena) + 1;
    assert(nq_leash_arena_rewind(arena, forged) == -1);
    const auto required = nq_leash_arena_used(arena);
    std::string snapshot(required, '\0');
    std::size_t snapshotSize = snapshot.size();
    assert(nq_leash_arena_snapshot(arena, snapshot.data(), &snapshotSize) == 0);
    assert(snapshotSize == required);
    auto *lane = nq_leash_lane_create(0, arena);
    assert(lane != nullptr || nq_leash_arena_regions(arena) > 0);
    nq_leash_lane_destroy(lane);

#if !defined(_WIN32)
    char path[] = "/tmp/noqeri-leash-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    const char payload[] = "leash async read";
    assert(write(fd, payload, sizeof(payload)) == static_cast<ssize_t>(sizeof(payload)));
    char readBack[sizeof(payload)]{};
    std::size_t bytes = 0;
    assert(nq_leash_async_read(fd, 0, readBack, sizeof(readBack), readDone, &bytes) == 0);
    assert(bytes == sizeof(payload) && std::memcmp(payload, readBack, sizeof(payload)) == 0);
    close(fd);
    unlink(path);
#endif
    nq_leash_arena_reset(arena);
    assert(nq_leash_arena_used(arena) == 0 && nq_leash_arena_regions(arena) == 0);
    nq_leash_arena_destroy(arena);
}
