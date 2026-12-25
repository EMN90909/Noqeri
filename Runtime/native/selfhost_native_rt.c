#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern int64_t nqNativeMainCompile(const uint8_t* sourcePtr, size_t sourceLen,
                                   uint8_t* outPtr, size_t outCap);
extern int64_t nqNativeMainCompileArm64(const uint8_t* sourcePtr, size_t sourceLen,
                                        uint8_t* outPtr, size_t outCap);
__attribute__((weak))
extern int64_t nqNativeMainDispatch(int32_t mode, const uint8_t* sourcePtr, size_t sourceLen,
                                    uint8_t* outPtr, size_t outCap);

// Simple bump-chunk arena for large (>4KB) local arrays in Noqeri-compiled functions.
typedef struct NqArenaChunk {
    struct NqArenaChunk* prev;
    size_t cap;
    size_t used;
    uint8_t data[];
} NqArenaChunk;

static NqArenaChunk* g_arena_head = NULL;

typedef struct NqArenaMark {
    NqArenaChunk* chunk;
    size_t used;
} NqArenaMark;

// Pack (chunk index/pointer) or use a small mark stack so mark fits in 64 bits.
#define NQ_MAX_MARKS 4096
static NqArenaMark g_marks[NQ_MAX_MARKS];
static size_t g_mark_sp = 0;

uint64_t nq_rt_arena_mark(void) {
    if (g_mark_sp >= NQ_MAX_MARKS) {
        fprintf(stderr, "noqeri native runtime: arena mark stack overflow\n");
        abort();
    }
    size_t idx = g_mark_sp++;
    g_marks[idx].chunk = g_arena_head;
    g_marks[idx].used = g_arena_head ? g_arena_head->used : 0;
    return (uint64_t)idx;
}

void* nq_rt_arena_alloc(size_t size) {
    size_t aligned = (size + 15u) & ~(size_t)15u;
    if (aligned == 0) aligned = 16;
    if (!g_arena_head || g_arena_head->used + aligned > g_arena_head->cap) {
        size_t chunk_cap = aligned > (16u * 1024u * 1024u) ? aligned : (16u * 1024u * 1024u);
        NqArenaChunk* c = (NqArenaChunk*)calloc(1, sizeof(NqArenaChunk) + chunk_cap);
        if (!c) {
            fprintf(stderr, "noqeri native runtime: out of memory allocating %zu bytes\n", size);
            abort();
        }
        c->prev = g_arena_head;
        c->cap = chunk_cap;
        c->used = 0;
        g_arena_head = c;
    }
    void* ptr = g_arena_head->data + g_arena_head->used;
    memset(ptr, 0, aligned);
    g_arena_head->used += aligned;
    return ptr;
}

void nq_rt_arena_reset(uint64_t mark_idx) {
    if (mark_idx >= g_mark_sp) return;
    NqArenaMark m = g_marks[mark_idx];
    g_mark_sp = (size_t)mark_idx;
    while (g_arena_head && g_arena_head != m.chunk) {
        NqArenaChunk* prev = g_arena_head->prev;
        free(g_arena_head);
        g_arena_head = prev;
    }
    if (g_arena_head) {
        g_arena_head->used = m.used;
    }
}

void nq_rt_bounds_trap(void) {
    fprintf(stderr, "noqeri native runtime: bounds check failed\n");
    abort();
}

void nq_rt_print_i64(int64_t val) {
    printf("%lld\n", (long long)val);
}

static char* trim_line(char* s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
    return s;
}

static int redundant_forward_proto(const char* clean) {
    if (strncmp(clean, "function ", 9) != 0) return 0;
    if (strchr(clean, '{') != NULL) return 0;
    return strchr(clean, '(') != NULL && strchr(clean, ')') != NULL;
}

static uint8_t* bundle_manifest(const char* root, const char* manifest_path, size_t* out_len) {
    FILE* mf = fopen(manifest_path, "rb");
    if (!mf) {
        fprintf(stderr, "cannot open manifest: %s\n", manifest_path);
        return NULL;
    }
    size_t cap = 1024 * 1024;
    size_t len = 0;
    uint8_t* buf = (uint8_t*)malloc(cap);
    const char* hdr = "module noqeri.compiler.selfhost.bundle\n";
    size_t hdr_len = strlen(hdr);
    memcpy(buf, hdr, hdr_len);
    len = hdr_len;

    char line[4096];
    while (fgets(line, sizeof(line), mf)) {
        char* rel = trim_line(line);
        if (*rel == '\0' || *rel == '#') continue;
        char full[8192];
        snprintf(full, sizeof(full), "%s/%s", root, rel);
        FILE* sf = fopen(full, "rb");
        if (!sf) {
            fprintf(stderr, "cannot open source: %s\n", full);
            free(buf);
            fclose(mf);
            return NULL;
        }
        char sline[16384];
        while (fgets(sline, sizeof(sline), sf)) {
            char copy[16384];
            size_t sl = strlen(sline);
            if (sl >= sizeof(copy)) sl = sizeof(copy) - 1;
            memcpy(copy, sline, sl);
            copy[sl] = '\0';
            char* clean = trim_line(copy);
            if (strncmp(clean, "module ", 7) == 0 || strncmp(clean, "import ", 7) == 0) continue;
            if (redundant_forward_proto(clean)) continue;
            while (len + sl + 2 > cap) {
                cap *= 2;
                buf = (uint8_t*)realloc(buf, cap);
            }
            memcpy(buf + len, sline, sl);
            len += sl;
            if (sl == 0 || sline[sl - 1] != '\n') buf[len++] = '\n';
        }
        if (len + 2 > cap) { cap *= 2; buf = (uint8_t*)realloc(buf, cap); }
        buf[len++] = '\n';
        fclose(sf);
    }
    fclose(mf);
    *out_len = len;
    return buf;
}

static uint8_t* read_single_file(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz + 1);
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    *out_len = n;
    return buf;
}

static const char* find_app_rt_path(char* buf, size_t cap) {
    const char* env_root = getenv("NOQERI_ROOT");
    if (env_root && env_root[0]) {
        snprintf(buf, cap, "%s/Runtime/native/selfhost_app_rt.c", env_root);
        if (access(buf, R_OK) == 0) return buf;
    }
    if (access("Runtime/native/selfhost_app_rt.c", R_OK) == 0) {
        snprintf(buf, cap, "Runtime/native/selfhost_app_rt.c");
        return buf;
    }
    char exe[2048];
    ssize_t elen = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (elen > 0) {
        exe[elen] = '\0';
        char* slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            snprintf(buf, cap, "%s/../Runtime/native/selfhost_app_rt.c", exe);
            if (access(buf, R_OK) == 0) return buf;
            snprintf(buf, cap, "%s/../../Runtime/native/selfhost_app_rt.c", exe);
            if (access(buf, R_OK) == 0) return buf;
        }
    }
    return NULL;
}

static int run_selftest(void) {
    const char* sample = "function main(): int {\n    let x: int = 40\n    return x + 2\n}\n";
    size_t slen = strlen(sample);
    size_t cap = 4u * 1024u * 1024u;
    uint8_t* out = (uint8_t*)malloc(cap);
    if (!out) return 1;
    int64_t obj = nqNativeMainCompile((const uint8_t*)sample, slen, out, cap);
    if (obj <= 0) { free(out); fprintf(stderr, "selftest: elf64 x64 failed (%lld)\n", (long long)obj); return 1; }
    if (!nqNativeMainDispatch) { free(out); return 0; }
    int64_t chk = nqNativeMainDispatch(1, (const uint8_t*)sample, slen, out, cap);
    if (chk < 0) { free(out); fprintf(stderr, "selftest: check failed (%lld)\n", (long long)chk); return 1; }
    int64_t ll = nqNativeMainDispatch(2, (const uint8_t*)sample, slen, out, cap);
    if (ll <= 0) { free(out); fprintf(stderr, "selftest: llvm emitter failed (%lld)\n", (long long)ll); return 1; }
    int64_t wg = nqNativeMainDispatch(3, (const uint8_t*)sample, slen, out, cap);
    if (wg <= 0) { free(out); fprintf(stderr, "selftest: spark wgsl failed (%lld)\n", (long long)wg); return 1; }
    int64_t rv = nqNativeMainDispatch(4, (const uint8_t*)sample, slen, out, cap);
    if (rv < 0) { free(out); fprintf(stderr, "selftest: rev verify failed (%lld)\n", (long long)rv); return 1; }
    int64_t sw = nqNativeMainDispatch(5, (const uint8_t*)sample, slen, out, cap);
    free(out);
    if (sw < 0) { fprintf(stderr, "selftest: swarm plan failed (%lld)\n", (long long)sw); return 1; }
    return 0;
}

static int run_build_exe(int argc, char** argv, int arg_start, const char* force_out) {
    int freestanding = 0, use_static = 0, bench_timed = 0, use_llvm = 0, use_rev = 0;
    const char* src_path = NULL;
    const char* out_path = force_out;
    for (int i = arg_start; i < argc; ++i) {
        if (strcmp(argv[i], "--freestanding") == 0) freestanding = 1;
        else if (strcmp(argv[i], "--static") == 0) use_static = 1;
        else if (strcmp(argv[i], "--bench-timed") == 0) bench_timed = 1;
        else if (strcmp(argv[i], "--rev") == 0) use_rev = 1;
        else if (strcmp(argv[i], "--backend=llvm") == 0) use_llvm = 1;
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (argv[i][0] != '-') {
            if (!src_path) src_path = argv[i];
            else if (!out_path) out_path = argv[i];
        }
    }
    if (!src_path || !out_path) {
        fprintf(stderr, "usage: %s build-exe [--freestanding] [--static] [--rev] [--backend=llvm] [--bench-timed] <source.noqeri> [-o <out>|<out>]\n", argv[0]);
        return 2;
    }
    size_t src_len = 0;
    uint8_t* src = read_single_file(src_path, &src_len);
    if (!src || src_len == 0) {
        fprintf(stderr, "noqeri native compiler: empty or unreadable input %s\n", src_path);
        free(src);
        return 1;
    }
    size_t out_cap = 16u * 1024u * 1024u;
    uint8_t* buf = (uint8_t*)malloc(out_cap);
    if (!buf) { free(src); return 1; }

    char tmp_obj[] = "/tmp/nq_build_XXXXXX";
    int tfd = mkstemp(tmp_obj);
    if (tfd < 0) { free(buf); free(src); return 1; }
    close(tfd);
    char tmp_file[512];
    snprintf(tmp_file, sizeof(tmp_file), "%s%s", tmp_obj, use_llvm ? ".ll" : ".o");
    remove(tmp_obj);

    if (use_llvm && !nqNativeMainDispatch) { free(buf); free(src); return 1; }
    int64_t written = use_llvm
        ? nqNativeMainDispatch(2, src, src_len, buf, out_cap)
        : nqNativeMainCompile(src, src_len, buf, out_cap);
    free(src);
    if (written <= 0) {
        fprintf(stderr, "noqeri native compiler: build failed (%lld)\n", (long long)written);
        free(buf);
        return 1;
    }
    FILE* tf = fopen(tmp_file, "wb");
    if (!tf) { free(buf); return 1; }
    fwrite(buf, 1, (size_t)written, tf);
    fclose(tf);
    free(buf);

    int rc = 1;
    if (freestanding && !use_llvm) {
        char start_s[512];
        snprintf(start_s, sizeof(start_s), "%s_start.S", tmp_obj);
        FILE* sf = fopen(start_s, "w");
        if (sf) {
            fprintf(sf,
                ".globl _start\n.globl nq_rt_bounds_trap\n.text\n"
                "_start:\n  andq $-16, %%rsp\n  call noqeri_entry\n  movq %%rax, %%rdi\n  movq $60, %%rax\n  syscall\n"
                "nq_rt_bounds_trap:\n  movq $103, %%rdi\n  movq $60, %%rax\n  syscall\n");
            fclose(sf);
            char cmd[2048];
            snprintf(cmd, sizeof(cmd),
                     "gcc -nostdlib -static -Wl,--gc-sections,-s -o '%s' '%s' '%s'",
                     out_path, tmp_file, start_s);
            rc = system(cmd);
            remove(start_s);
        }
    } else {
        char rt_path[4096];
        if (!find_app_rt_path(rt_path, sizeof(rt_path))) {
            fprintf(stderr, "noqeri native compiler: cannot locate Runtime/native/selfhost_app_rt.c (set NOQERI_ROOT)\n");
            remove(tmp_file);
            return 1;
        }
        int has_main = 0;
        if (!use_llvm) {
            char nm_cmd[1024];
            snprintf(nm_cmd, sizeof(nm_cmd), "nm -g --defined-only '%s' 2>/dev/null | grep -q ' T main$'", tmp_file);
            if (system(nm_cmd) == 0) has_main = 1;
        } else {
            char ll_cmd[1024];
            snprintf(ll_cmd, sizeof(ll_cmd), "grep -q 'define i64 @main(' '%s' 2>/dev/null", tmp_file);
            if (system(ll_cmd) == 0) has_main = 1;
        }
        char cmd[8192];
        const char* cc = use_llvm ? "clang -O3" : "gcc -O2";
        snprintf(cmd, sizeof(cmd),
                 "%s -Wl,-z,noexecstack %s %s %s %s '%s' '%s' -lpthread -lm -o '%s'",
                 cc,
                 has_main ? "-DNQ_APP_NO_MAIN" : "",
                 bench_timed ? "-DNQ_APP_BENCH_TIMED" : "",
                 use_static ? "-static" : "",
                 use_rev ? "-DNQ_REV_ENABLED" : "",
                 tmp_file, rt_path, out_path);
        rc = system(cmd);
    }
    remove(tmp_file);
    return (rc == 0) ? 0 : 1;
}

int main(int argc, char** argv) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) == 0) {
        if (rl.rlim_cur < 64ULL * 1024ULL * 1024ULL) {
            rl.rlim_cur = 64ULL * 1024ULL * 1024ULL;
            if (rl.rlim_max < rl.rlim_cur) rl.rlim_cur = rl.rlim_max;
            setrlimit(RLIMIT_STACK, &rl);
        }
    }
    if (argc >= 2 && strcmp(argv[1], "--version") == 0) {
        printf("noqeri 0.1.6 (selfhost-nir)\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "targets") == 0) {
        printf("x86_64-linux-gnu\nx86_64-unknown-none\naarch64-linux-gnu\naarch64-unknown-none\ncortex-m0plus\ncortex-m4\nriscv32\nllvm-ir\nwgsl\n");
        return 0;
    }
    if (argc >= 2 && (strcmp(argv[1], "--selftest") == 0 || strcmp(argv[1], "selftest") == 0)) {
        return run_selftest();
    }
    if (argc >= 3 && (strcmp(argv[1], "check") == 0 || strcmp(argv[1], "rev") == 0 || strcmp(argv[1], "swarm") == 0)) {
        if (strcmp(argv[1], "rev") == 0 && argc >= 5 && (strcmp(argv[2], "record") == 0 || strcmp(argv[2], "replay") == 0)) {
            setenv("NOQERI_REV_MODE", argv[2], 1);
            setenv("NOQERI_REV_TRACE", argv[3], 1);
            execvp(argv[4], &argv[4]);
            perror("rev execvp");
            return 127;
        }
        const char* path = (strcmp(argv[1], "rev") == 0 && argc >= 4 && strcmp(argv[2], "verify") == 0) ? argv[3] : argv[2];
        size_t slen = 0;
        uint8_t* src = read_single_file(path, &slen);
        if (!src || slen == 0) {
            fprintf(stderr, "noqeri native compiler: empty or unreadable input %s\n", path);
            free(src);
            return 1;
        }
        int mode = (strcmp(argv[1], "check") == 0) ? 1 : (strcmp(argv[1], "rev") == 0 ? 4 : 5);
        int64_t res = nqNativeMainDispatch(mode, src, slen, NULL, 0);
        free(src);
        if (res < 0) {
            fprintf(stderr, "noqeri %s failed (%lld) on %s\n", argv[1], (long long)res, path);
            return 1;
        }
        if (mode == 1) printf("check succeeded: \"%s\" backend=selfhost-nir leash=ok loom=ok rev=ok\n", path);
        else if (mode == 4) printf("rev verified: \"%s\" effects=%lld\n", path, (long long)res);
        else printf("swarm plan: \"%s\" kernels=%lld\n", path, (long long)res);
        return 0;
    }
    if (argc >= 4 && (strcmp(argv[1], "compile-llvm") == 0 || strcmp(argv[1], "compute-wgsl") == 0)) {
        size_t slen = 0;
        uint8_t* src = read_single_file(argv[2], &slen);
        if (!src || slen == 0) { free(src); return 1; }
        size_t out_cap = 8u * 1024u * 1024u;
        uint8_t* out = (uint8_t*)malloc(out_cap);
        if (!out) { free(src); return 1; }
        int mode = strcmp(argv[1], "compile-llvm") == 0 ? 2 : 3;
        int64_t written = nqNativeMainDispatch(mode, src, slen, out, out_cap);
        free(src);
        if (written <= 0) {
            fprintf(stderr, "noqeri %s failed (%lld)\n", argv[1], (long long)written);
            free(out);
            return 1;
        }
        FILE* of = fopen(argv[3], "wb");
        if (!of) { free(out); return 1; }
        fwrite(out, 1, (size_t)written, of);
        fclose(of);
        free(out);
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "build-exe") == 0) {
        return run_build_exe(argc, argv, 2, NULL);
    }
    if (argc >= 3 && strcmp(argv[1], "run") == 0) {
        char tmp_exe[] = "/tmp/nq_run_XXXXXX";
        int fd = mkstemp(tmp_exe);
        if (fd < 0) return 1;
        close(fd);
        int brc = run_build_exe(argc, argv, 2, tmp_exe);
        if (brc != 0) { remove(tmp_exe); return brc; }
        int rc = system(tmp_exe);
        remove(tmp_exe);
        return WIFEXITED(rc) ? WEXITSTATUS(rc) : 1;
    }

    size_t src_len = 0;
    uint8_t* src = NULL;
    const char* out_path = NULL;
    int arm64 = 0;
    if (argc == 5 && strcmp(argv[1], "compile-manifest") == 0) {
        src = bundle_manifest(argv[2], argv[3], &src_len);
        out_path = argv[4];
    } else if (argc == 5 && strcmp(argv[1], "compile-manifest-arm64") == 0) {
        src = bundle_manifest(argv[2], argv[3], &src_len);
        out_path = argv[4];
        arm64 = 1;
    } else if (argc == 4 && strcmp(argv[1], "compile") == 0) {
        src = read_single_file(argv[2], &src_len);
        out_path = argv[3];
    } else if (argc == 4 && strcmp(argv[1], "compile-arm64") == 0) {
        src = read_single_file(argv[2], &src_len);
        out_path = argv[3];
        arm64 = 1;
    } else {
        fprintf(stderr,
                "usage:\n  %s --version | targets | --selftest\n  %s check <source.noqeri>\n"
                "  %s compile <source.noqeri> <out.o>\n  %s compile-arm64 <source.noqeri> <out.o>\n"
                "  %s compile-llvm <source.noqeri> <out.ll>\n  %s compute-wgsl <source.noqeri> <out.wgsl>\n"
                "  %s build-exe [--freestanding] [--static] [--rev] [--backend=llvm] <src.noqeri> -o <exe>\n"
                "  %s run <source.noqeri>\n  %s rev verify <source.noqeri>\n"
                "  %s compile-manifest <root> <manifest> <out.o>\n",
                argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
        return 2;
    }
    if (!src || src_len == 0) {
        fprintf(stderr, "noqeri native compiler: empty or unreadable input\n");
        free(src);
        return 1;
    }
    size_t out_cap = 16u * 1024u * 1024u;
    uint8_t* out = (uint8_t*)malloc(out_cap);
    if (!out) return 1;
    int64_t written = arm64 ? nqNativeMainCompileArm64(src, src_len, out, out_cap)
                            : nqNativeMainCompile(src, src_len, out, out_cap);
    if (written < 0) {
        fprintf(stderr, "noqeri native compiler: compilation failed with status %lld\n", (long long)written);
        free(out);
        free(src);
        return 1;
    }
    FILE* of = fopen(out_path, "wb");
    if (!of) {
        fprintf(stderr, "noqeri native compiler: cannot write %s\n", out_path);
        free(out);
        free(src);
        return 1;
    }
    fwrite(out, 1, (size_t)written, of);
    fclose(of);
    fprintf(stderr, "Wrote native ELF64 object: %s (%lld bytes)\n", out_path, (long long)written);
    free(out);
    free(src);
    return 0;
}
