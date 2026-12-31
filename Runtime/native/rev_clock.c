// OS-only capability provider; journal policy, authentication and replay stay in Noqeri.
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <time.h>

int64_t nq_rev_monotonic_millis(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    if (ts.tv_sec < 0 || (uint64_t)ts.tv_sec > (uint64_t)(INT64_MAX - 999) / 1000) return -1;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
