#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
int64_t bench_image(void) {
    int64_t* pixels = (int64_t*)malloc(1048576 * sizeof(int64_t));
    for (int64_t y = 0; y < 1024; ++y)
        for (int64_t x = 0; x < 1024; ++x) {
            int64_t r = (x + y * 3) % 256;
            int64_t g = (x * 7 + y * 13) % 256;
            int64_t b = (x + y) % 256;
            pixels[y * 1024 + x] = (r * 65536) + (g * 256) + b;
        }
    int64_t cs = 0;
    for (int64_t i = 0; i < 1048576; ++i) cs += pixels[i];
    free(pixels);
    return cs;
}
int main(void) {
    struct timespec s, e; clock_gettime(CLOCK_MONOTONIC, &s);
    int64_t res = bench_image();
    clock_gettime(CLOCK_MONOTONIC, &e);
    double elapsed = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) * 1e-9;
    printf("C\timage_heavy\t%lld\t%.6f\n", (long long)res, elapsed);
    return 0;
}
