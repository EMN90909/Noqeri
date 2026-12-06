#include <stdio.h>
#include <stdint.h>
#include <time.h>
int64_t bench_sort(void) {
    int64_t arr[8000];
    int64_t seed = 12345;
    for (int64_t i = 0; i < 8000; ++i) {
        seed = (seed * 1103515245 + 12345) % 2147483648;
        arr[i] = seed % 100000;
    }
    for (int64_t j = 1; j < 8000; ++j) {
        int64_t key = arr[j], k = j - 1;
        while (k >= 0 && arr[k] > key) { arr[k + 1] = arr[k]; --k; }
        arr[k + 1] = key;
    }
    int64_t cs = 0;
    for (int64_t idx = 0; idx < 8000; ++idx) {
        if (idx < 8000 - 1 && arr[idx] > arr[idx + 1]) return -1;
        cs += arr[idx] * (idx + 1);
    }
    return cs;
}
int main(void) {
    struct timespec s, e; clock_gettime(CLOCK_MONOTONIC, &s);
    int64_t res = bench_sort();
    clock_gettime(CLOCK_MONOTONIC, &e);
    double elapsed = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) * 1e-9;
    printf("C\tsort_heavy\t%lld\t%.6f\n", (long long)res, elapsed);
    return 0;
}
