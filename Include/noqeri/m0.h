// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef NOQERI_M0_H
#define NOQERI_M0_H

#include <stddef.h>
#include <stdint.h>
#include "abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* M0 is the deliberately small C boundary used by generated C11 code and
 * native embedders.  It contains no C++ types, exceptions, ownership hidden
 * in callbacks, or allocator-specific layout. */
#define NOQERI_M0_ABI_VERSION 1u

typedef struct NqonSlice {
    const uint8_t *data;
    size_t len;
} NqonSlice;

typedef struct NqonOwnedSlice {
    uint8_t *data;
    size_t len;
} NqonOwnedSlice;

typedef int64_t (*noqeri_c_entry_fn)(const noqeri_abi *abi);

uint32_t noqeri_m0_abi_version(void);

/* The default allocator is malloc/free-compatible.  Aligned allocation is
 * available for Etch kernels and always remains releasable with noqeri_free. */
void *noqeri_alloc(size_t bytes);
void *noqeri_alloc_aligned(size_t bytes, size_t alignment);
void noqeri_free(void *ptr);

int32_t noqeri_slice_is_valid(NqonSlice slice);
int32_t noqeri_slice_copy(NqonSlice source, NqonOwnedSlice *out);
void noqeri_owned_slice_release(NqonOwnedSlice *slice);

/* Generated C lowering uses this exact entry shape. */
int64_t noqeri_entry(const noqeri_abi *abi);

#ifdef __cplusplus
}
#endif

#endif
