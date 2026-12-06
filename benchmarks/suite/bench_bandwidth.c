#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

int64_t bench_bandwidth(int64_t n) {
    int64_t* a = (int64_t*)malloc((size_t)n * sizeof(int64_t));
    if (!a) return -1;
    for (int64_t i = 0; i < n; ++i) a[i] = (i * 7 + 3) % 1000;
    for (int64_t i = 0; i < n; ++i) a[i] = a[i] * 3 + 1;
    int64_t sum = 0;
    for (int64_t i = 0; i < n; ++i) sum += a[i];
    free(a);
    return sum;
}

int main(void) {
    struct timespec s, e;
    clock_gettime(CLOCK_MONOTONIC, &s);
    int64_t res = bench_bandwidth(8388608);
    clock_gettime(CLOCK_MONOTONIC, &e);
    double elapsed = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) * 1e-9;
    printf("C\tbandwidth\t%lld\t%.6f\n", (long long)res, elapsed);
    return 0;
}
