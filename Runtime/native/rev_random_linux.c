// Narrow OS capability provider. All journal, AEAD and replay policy is Noqeri.
#include <stdint.h>
#include <stddef.h>
#include <errno.h>
#include <sys/random.h>

int64_t nq_rev_random44(uint8_t *out) {
    if (!out) return -1;
    size_t off = 0;
    while (off < 44) {
        ssize_t n = getrandom(out + off, 44 - off, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}
