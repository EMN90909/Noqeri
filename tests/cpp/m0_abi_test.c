/* SPDX-License-Identifier: MIT OR Apache-2.0 */
#include "noqeri/m0.h"
#include <assert.h>
#include <string.h>

int main(void) {
    assert(noqeri_m0_abi_version() == NOQERI_M0_ABI_VERSION);
    assert(noqeri_slice_is_valid((NqonSlice){0, 0}) == 1);
    assert(noqeri_slice_is_valid((NqonSlice){0, 1}) == 0);
    const uint8_t bytes[] = {1, 2, 3, 4};
    NqonOwnedSlice copy = {0, 0};
    assert(noqeri_slice_copy((NqonSlice){bytes, sizeof(bytes)}, &copy) == 0);
    assert(copy.len == sizeof(bytes) && memcmp(copy.data, bytes, sizeof(bytes)) == 0);
    noqeri_owned_slice_release(&copy);
    assert(copy.data == 0 && copy.len == 0);
    void *aligned = noqeri_alloc_aligned(64, 64);
    assert(aligned != 0 && ((uintptr_t)aligned % 64u) == 0);
    noqeri_free(aligned);
    return 0;
}
