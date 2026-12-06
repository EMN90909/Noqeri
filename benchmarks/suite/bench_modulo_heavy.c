#include <stdio.h>
#include <stdint.h>
#include <time.h>
int64_t bench_modulo(int64_t iterations) {
    int64_t sum = 0;
    for (int64_t i = 1; i <= iterations; ++i) sum += (i * 37 + 13) % 997;
    return sum;
}
int main(void) {
    struct timespec s, e; clock_gettime(CLOCK_MONOTONIC, &s);
    int64_t res = bench_modulo(100000000);
    clock_gettime(CLOCK_MONOTONIC, &e);
    double elapsed = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) * 1e-9;
    printf("C\tmodulo_heavy\t%lld\t%.6f\n", (long long)res, elapsed);
    return 0;
}
