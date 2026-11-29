// SPDX-License-Identifier: MIT OR Apache-2.0
#include "noqeri/m0.h"

#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
bool validAlignment(size_t alignment) {
    return alignment >= sizeof(void*) && (alignment & (alignment - 1u)) == 0;
}
}

extern "C" uint32_t noqeri_m0_abi_version(void) { return NOQERI_M0_ABI_VERSION; }

extern "C" void *noqeri_alloc_aligned(size_t bytes, size_t alignment) {
    if (!bytes || !validAlignment(alignment)) return nullptr;
    if (bytes > std::numeric_limits<size_t>::max() - alignment - sizeof(void*)) return nullptr;
    auto *raw = static_cast<uint8_t *>(std::malloc(bytes + alignment + sizeof(void*)));
    if (!raw) return nullptr;
    const auto start = reinterpret_cast<uintptr_t>(raw + sizeof(void*));
    const auto aligned = (start + alignment - 1u) & ~(static_cast<uintptr_t>(alignment) - 1u);
    auto **owner = reinterpret_cast<void **>(aligned) - 1;
    *owner = raw;
    return reinterpret_cast<void *>(aligned);
}

extern "C" void *noqeri_alloc(size_t bytes) {
    return noqeri_alloc_aligned(bytes, alignof(max_align_t));
}

extern "C" void noqeri_free(void *ptr) {
    if (!ptr) return;
    auto **owner = reinterpret_cast<void **>(ptr) - 1;
    void *raw = *owner;
    std::free(raw);
}

extern "C" int32_t noqeri_slice_is_valid(NqonSlice slice) {
    if (slice.len == 0) return 1;
    return slice.data != nullptr ? 1 : 0;
}

extern "C" int32_t noqeri_slice_copy(NqonSlice source, NqonOwnedSlice *out) {
    if (!out || !noqeri_slice_is_valid(source)) return -1;
    out->data = nullptr;
    out->len = 0;
    if (!source.len) return 0;
    auto *copy = static_cast<uint8_t *>(noqeri_alloc(source.len));
    if (!copy) return -2;
    std::memcpy(copy, source.data, source.len);
    out->data = copy;
    out->len = source.len;
    return 0;
}

extern "C" void noqeri_owned_slice_release(NqonOwnedSlice *slice) {
    if (!slice) return;
    noqeri_free(slice->data);
    slice->data = nullptr;
    slice->len = 0;
}
