#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    if (size > SIZE_MAX - 15u) {
        fputs("noqeri native app runtime: allocation size overflow\n", stderr);
        exit(102);
    }
    size_t aligned = (size + 15u) & ~(size_t)15u;
    if (aligned == 0) aligned = 16;
    if (!g_app_arena_head || aligned > g_app_arena_head->cap - g_app_arena_head->used) {
        size_t cap = aligned > (4u * 1024u * 1024u) ? aligned : (4u * 1024u * 1024u);
        if (cap > SIZE_MAX - sizeof(NqAppArenaChunk)) {
            fputs("noqeri native app runtime: arena capacity overflow\n", stderr);
            exit(102);
        }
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

// AArch64 integer divide does not trap like x86-64. The emitted guard calls
// this OS capability only on division/remainder by zero or signed overflow.
void nq_rt_arithmetic_trap(void) {
    raise(SIGFPE);
    _Exit(136);
}

// Swarm POSIX pthread parallel-for dispatch helper.
typedef struct NqSwarmWorkerArg {
    int64_t start;
    int64_t end;
    int64_t (*fn)(int64_t, int64_t);
    int64_t ctx;
} NqSwarmWorkerArg;

static void* nq_swarm_worker_trampoline(void* p) {
    NqSwarmWorkerArg* arg = (NqSwarmWorkerArg*)p;
    for (int64_t i = arg->start; i < arg->end; ++i) {
        arg->fn(i, arg->ctx);
    }
    return NULL;
}

int64_t noqeri_swarm_run(int64_t count, int64_t (*fn)(int64_t, int64_t), int64_t ctx, int64_t workers) {
    if (!fn || count <= 0) return 0;
    if (workers <= 1 || count < 64) {
        for (int64_t i = 0; i < count; ++i) fn(i, ctx);
        return count;
    }
    if (workers > 16) workers = 16;
    pthread_t threads[16];
    NqSwarmWorkerArg args[16];
    int64_t chunk = (count + workers - 1) / workers;
    int launched = 0;
    for (int64_t w = 0; w < workers; ++w) {
        int64_t s = w * chunk;
        int64_t e = s + chunk;
        if (s >= count) break;
        if (e > count) e = count;
        args[launched].start = s;
        args[launched].end = e;
        args[launched].fn = fn;
        args[launched].ctx = ctx;
        if (pthread_create(&threads[launched], NULL, nq_swarm_worker_trampoline, &args[launched]) == 0) {
            launched++;
        } else {
            nq_swarm_worker_trampoline(&args[launched]);
        }
    }
    for (int i = 0; i < launched; ++i) {
        pthread_join(threads[i], NULL);
    }
    return count;
}

// Retained ABI symbols for old linked objects, not a journal implementation.
// NQREV2 had an unauthenticated, non-cryptographic chain and silently returned
// live effects on write failures. Never claim to record or replay it.
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res) {
    (void)sym; (void)arg;
    const char* mode = getenv("NOQERI_REV_MODE");
    if (mode && strcmp(mode, "record") == 0) {
        fputs("noqeri: legacy NQREV2 recording is disabled\n", stderr);
        exit(104);
    }
    return res;
}
int64_t nq_rev_replay_effect(uint64_t sym, int64_t arg, int64_t* out_res) {
    (void)sym; (void)arg; (void)out_res;
    const char* mode = getenv("NOQERI_REV_MODE");
    if (mode && strcmp(mode, "replay") == 0) {
        fputs("noqeri: legacy NQREV2 replay is disabled\n", stderr);
        exit(104);
    }
    return 0;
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
