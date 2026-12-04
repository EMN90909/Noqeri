#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Provided by Loom in binaries/objects built with one or more --embed assets.
 * Names are UTF-8 basenames, unique within the image. Returned storage is
 * immutable and valid for the life of the executable. NULL means not found.
 */
struct nq_embedded_asset_record {
    const char* name;
    const unsigned char* data;
    size_t size;
};
const struct nq_embedded_asset_record* nq_embedded_asset_lookup(const char* name);
#ifdef __cplusplus
}
#endif
