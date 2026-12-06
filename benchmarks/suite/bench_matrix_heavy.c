#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
int64_t bench_matrix(void) {
    int64_t* A = (int64_t*)malloc(262144 * sizeof(int64_t));
    int64_t* B = (int64_t*)malloc(262144 * sizeof(int64_t));
    int64_t* C = (int64_t*)malloc(262144 * sizeof(int64_t));
    for (int64_t i = 0; i < 512; ++i) {
        for (int64_t j = 0; j < 512; ++j) {
            A[i * 512 + j] = (i + j) % 100;
            B[i * 512 + j] = (i * j + 1) % 100;
            C[i * 512 + j] = 0;
        }
    }
    for (int64_t i = 0; i < 512; ++i) {
        for (int64_t k = 0; k < 512; ++k) {
            int64_t r = A[i * 512 + k];
            for (int64_t j = 0; j < 512; ++j) C[i * 512 + j] += r * B[k * 512 + j];
        }
    }
    int64_t total = 0;
    for (int64_t idx = 0; idx < 262144; ++idx) total += C[idx];
    free(A); free(B); free(C);
    return total;
}
int main(void) {
    struct timespec s, e; clock_gettime(CLOCK_MONOTONIC, &s);
    int64_t res = bench_matrix();
    clock_gettime(CLOCK_MONOTONIC, &e);
    double elapsed = (e.tv_sec - s.tv_sec) + (e.tv_nsec - s.tv_nsec) * 1e-9;
    printf("C\tmatrix_heavy\t%lld\t%.6f\n", (long long)res, elapsed);
    return 0;
}
