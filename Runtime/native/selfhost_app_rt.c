#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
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

// Deterministic REV binary journal hooks ("NQREV3\0\0" framing with sequence, redaction, mutex concurrency safety, and fail-closed I/O).
static pthread_mutex_t g_rev_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_rev_chain = 14695981039346656037ULL;
static uint64_t g_rev_seq = 0;
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res) {
    const char* trace = getenv("NOQERI_REV_TRACE");
    const char* mode = getenv("NOQERI_REV_MODE");
    if (!trace || !mode || strcmp(mode, "record") != 0) return res;
    const char* redact_env = getenv("NOQERI_REV_REDACT");
    int redact = (redact_env && strcmp(redact_env, "1") == 0);
    pthread_mutex_lock(&g_rev_mutex);
    FILE* f = fopen(trace, "ab+");
    if (!f) {
        pthread_mutex_unlock(&g_rev_mutex);
        fprintf(stderr, "NQREV3 fail-closed: cannot open trace '%s' for recording\n", trace);
        abort();
    }
    fseek(f, 0, SEEK_END);
    if (ftell(f) == 0) {
        const uint8_t hdr[20] = {'N','Q','R','E','V','3',0,0, 3,0,0,0, 0,0,0,0, 32,0,0,0};
        if (fwrite(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
            fclose(f);
            pthread_mutex_unlock(&g_rev_mutex);
            fprintf(stderr, "NQREV3 fail-closed: header write failed\n");
            abort();
        }
        g_rev_chain = 14695981039346656037ULL;
        g_rev_seq = 0;
    }
    uint64_t logged_arg = redact ? (uint64_t)0x5245444143544544ULL : (uint64_t)arg;
    g_rev_chain = (g_rev_chain ^ sym ^ logged_arg ^ (uint64_t)res ^ g_rev_seq) * 1099511628211ULL;
    uint64_t rec[5] = {g_rev_seq, sym, logged_arg, (uint64_t)res, g_rev_chain};
    if (fwrite(rec, sizeof(uint64_t), 5, f) != 5 || fflush(f) != 0) {
        fclose(f);
        pthread_mutex_unlock(&g_rev_mutex);
        fprintf(stderr, "NQREV3 fail-closed: event write failed\n");
        abort();
    }
    fclose(f);
    g_rev_seq++;
    pthread_mutex_unlock(&g_rev_mutex);
    return res;
}

int64_t nq_rev_replay_effect(uint64_t sym, int64_t arg, int64_t* out_res) {
    const char* trace = getenv("NOQERI_REV_TRACE");
    const char* mode = getenv("NOQERI_REV_MODE");
    if (!trace || !mode || strcmp(mode, "replay") != 0) return 0;
    const char* redact_env = getenv("NOQERI_REV_REDACT");
    int redact = (redact_env && strcmp(redact_env, "1") == 0);
    static int g_rf_init = 0;
    static int g_rf_err = 0;
    static uint64_t* g_recs = NULL;
    static uint8_t* g_used = NULL;
    static size_t g_rec_count = 0;
    static size_t g_rseq = 0;
    pthread_mutex_lock(&g_rev_mutex);
    if (!g_rf_init) {
        g_rf_init = 1;
        g_rf_err = 0;
        g_rseq = 0;
        g_rec_count = 0;
        FILE* rf = fopen(trace, "rb");
        if (!rf) { g_rf_err = -1; pthread_mutex_unlock(&g_rev_mutex); return -1; }
        uint8_t hdr[20];
        if (fread(hdr, 1, sizeof(hdr), rf) != sizeof(hdr) || memcmp(hdr, "NQREV3\0\0", 8) != 0) {
            fclose(rf);
            g_rf_err = -2;
            pthread_mutex_unlock(&g_rev_mutex);
            return -2;
        }
        size_t cap = 64;
        g_recs = (uint64_t*)malloc(cap * 5 * sizeof(uint64_t));
        if (!g_recs) { fclose(rf); g_rf_err = -1; pthread_mutex_unlock(&g_rev_mutex); return -1; }
        uint64_t chain = 14695981039346656037ULL;
        uint64_t seq = 0;
        uint64_t rec[5];
        for (;;) {
            size_t got = fread(rec, 1, sizeof(rec), rf);
            if (got == 0) break;
            if (got != sizeof(rec)) {
                fclose(rf);
                free(g_recs);
                g_recs = NULL;
                g_rf_err = -3;
                pthread_mutex_unlock(&g_rev_mutex);
                return -3;
            }
            if (rec[0] != seq) {
                fclose(rf);
                free(g_recs);
                g_recs = NULL;
                g_rf_err = -4;
                pthread_mutex_unlock(&g_rev_mutex);
                return -4;
            }
            chain = (chain ^ rec[1] ^ rec[2] ^ rec[3] ^ rec[0]) * 1099511628211ULL;
            if (rec[4] != chain) {
                fclose(rf);
                free(g_recs);
                g_recs = NULL;
                g_rf_err = -5;
                pthread_mutex_unlock(&g_rev_mutex);
                return -5;
            }
            if (g_rec_count >= cap) {
                cap *= 2;
                uint64_t* grown = (uint64_t*)realloc(g_recs, cap * 5 * sizeof(uint64_t));
                if (!grown) {
                    fclose(rf);
                    free(g_recs);
                    g_recs = NULL;
                    g_rf_err = -1;
                    pthread_mutex_unlock(&g_rev_mutex);
                    return -1;
                }
                g_recs = grown;
            }
            memcpy(&g_recs[g_rec_count * 5], rec, sizeof(rec));
            g_rec_count++;
            seq++;
        }
        fclose(rf);
        g_used = (uint8_t*)calloc(g_rec_count > 0 ? g_rec_count : 1, 1);
        if (!g_used) {
            free(g_recs);
            g_recs = NULL;
            g_rf_err = -1;
            pthread_mutex_unlock(&g_rev_mutex);
            return -1;
        }
    }
    if (g_rf_err < 0) { int err = g_rf_err; pthread_mutex_unlock(&g_rev_mutex); return err; }
    uint64_t expected_arg = redact ? (uint64_t)0x5245444143544544ULL : (uint64_t)arg;
    while (g_rseq < g_rec_count && g_used[g_rseq]) g_rseq++;
    if (g_rseq >= g_rec_count) { pthread_mutex_unlock(&g_rev_mutex); return -3; }
    size_t match_idx = g_rec_count;
    if (!g_used[g_rseq] && g_recs[g_rseq * 5 + 1] == sym && g_recs[g_rseq * 5 + 2] == expected_arg) {
        match_idx = g_rseq;
    } else {
        for (size_t i = g_rseq; i < g_rec_count; ++i) {
            if (!g_used[i] && g_recs[i * 5 + 1] == sym && g_recs[i * 5 + 2] == expected_arg) {
                match_idx = i;
                break;
            }
        }
    }
    if (match_idx >= g_rec_count) { pthread_mutex_unlock(&g_rev_mutex); return -4; }
    g_used[match_idx] = 1;
    if (out_res) *out_res = (int64_t)g_recs[match_idx * 5 + 3];
    while (g_rseq < g_rec_count && g_used[g_rseq]) g_rseq++;
    pthread_mutex_unlock(&g_rev_mutex);
    return 1;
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
