#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct NqAppArenaChunk {
    struct NqAppArenaChunk* prev;
    size_t cap;
    size_t used;
    uint8_t data[];
} NqAppArenaChunk;

static NqAppArenaChunk* g_app_arena_head = NULL;
typedef struct { NqAppArenaChunk* chunk; size_t used; } NqAppArenaMark;
static NqAppArenaMark g_app_marks[4096];
static size_t g_app_mark_top = 0;

uint64_t nq_rt_arena_mark(void) {
    if (g_app_mark_top >= 4096u) {
        fprintf(stderr, "noqeri native app runtime: arena mark overflow\n");
        exit(101);
    }
    size_t idx = g_app_mark_top++;
    g_app_marks[idx].chunk = g_app_arena_head;
    g_app_marks[idx].used = g_app_arena_head ? g_app_arena_head->used : 0;
    return (uint64_t)idx;
}

void* nq_rt_arena_alloc(size_t size) {
    size_t aligned = (size + 15u) & ~(size_t)15u;
    if (aligned == 0) aligned = 16;
    if (!g_app_arena_head || g_app_arena_head->used + aligned > g_app_arena_head->cap) {
        size_t cap = aligned > (4u * 1024u * 1024u) ? aligned : (4u * 1024u * 1024u);
        NqAppArenaChunk* c = (NqAppArenaChunk*)calloc(1, sizeof(NqAppArenaChunk) + cap);
        if (!c) {
            fprintf(stderr, "noqeri native app runtime: out of memory (%zu bytes)\n", aligned);
            exit(102);
        }
        c->prev = g_app_arena_head;
        c->cap = cap;
        c->used = 0;
        g_app_arena_head = c;
    }
    void* ptr = g_app_arena_head->data + g_app_arena_head->used;
    g_app_arena_head->used += aligned;
    return ptr;
}

void nq_rt_arena_reset(uint64_t mark_idx) {
    if (mark_idx >= g_app_mark_top) return;
    NqAppArenaMark m = g_app_marks[mark_idx];
    g_app_mark_top = (size_t)mark_idx;
    while (g_app_arena_head && g_app_arena_head != m.chunk) {
        NqAppArenaChunk* prev = g_app_arena_head->prev;
        free(g_app_arena_head);
        g_app_arena_head = prev;
    }
    if (g_app_arena_head) {
        g_app_arena_head->used = m.used;
    }
}

void nq_rt_bounds_trap(void) {
    fprintf(stderr, "noqeri native app runtime: array bounds check failed\n");
    exit(103);
}

#ifdef NQ_APP_BENCH_TIMED
#include <time.h>
static int64_t g_bench_last_print = 0;
static int g_bench_has_print = 0;
void nq_rt_print_i64(int64_t val) {
    g_bench_last_print = val;
    g_bench_has_print = 1;
}
#else
void nq_rt_print_i64(int64_t val) {
    printf("%lld\n", (long long)val);
}
#endif

#ifndef NQ_APP_NO_MAIN
extern int64_t noqeri_entry(void);
int main(void) {
#ifdef NQ_APP_BENCH_TIMED
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    int64_t res = noqeri_entry();
    clock_gettime(CLOCK_MONOTONIC, &end);
    double elapsed = (double)(end.tv_sec - start.tv_sec) + (double)(end.tv_nsec - start.tv_nsec) / 1e9;
    printf("%lld\t%.6f\n", (long long)(g_bench_has_print ? g_bench_last_print : res), elapsed);
#else
    (void)noqeri_entry();
#endif
    return 0;
}
#endif
