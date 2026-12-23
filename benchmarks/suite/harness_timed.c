#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#include <stdio.h>
#include <time.h>
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "abi.h"

extern int64_t noqeri_entry(noqeri_abi* abi);

static char out_buf[128];
static size_t out_len = 0;

static int32_t write_output(void* ctx, const char* data, size_t size) {
    if (!data || size == 0) return 0;
    for (size_t i = 0; i < size; ++i) {
        if (data[i] == '\n' || data[i] == '\r') continue;
        if (out_len + 1 < sizeof(out_buf)) {
            out_buf[out_len++] = data[i];
        }
    }
    out_buf[out_len] = '\0';
    return 0;
}

int main(void) {
    noqeri_abi abi = {0};
    abi.abi_version = NOQERI_ABI_VERSION;
    abi.struct_size = sizeof(noqeri_abi);
    abi.write = write_output;

#ifdef _WIN32
    LARGE_INTEGER frequency, start, end;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
#else
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
#endif
    int64_t res = noqeri_entry(&abi);
#ifdef _WIN32
    QueryPerformanceCounter(&end);
    double elapsed = (double)(end.QuadPart - start.QuadPart) / (double)frequency.QuadPart;
#else
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) / 1e9;
#endif
    if (out_len > 0) {
        printf("%s\t%.6f\n", out_buf, elapsed);
    } else {
        printf("%ld\t%.6f\n", res, elapsed);
    }
    return 0;
}
