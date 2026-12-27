#define _POSIX_C_SOURCE 200809L
#include <errno.h>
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

static int run_argv(const char* const* argv) {
    if (!argv || !argv[0]) return 127;
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) {
        perror("noqeri native compiler: fork");
        return 127;
    }
    if (pid == 0) {
        execvp(argv[0], (char* const*)argv);
        perror(argv[0]);
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return 127;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}

#include "sira_cli.h"

static uint16_t rd_u16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd_u64(const uint8_t* p) {
    return (uint64_t)rd_u32(p) | ((uint64_t)rd_u32(p + 4) << 32);
}

static int buffer_has_main_elf64(const uint8_t* buf, size_t len) {
    if (!buf || len < 64) return 0;
    if (buf[0] != 0x7f || buf[1] != 'E' || buf[2] != 'L' || buf[3] != 'F') return 0;
    if (buf[4] != 2 || buf[5] != 1) return 0; // ELFCLASS64, ELFDATA2LSB
    uint64_t shoff = rd_u64(buf + 40);
    uint16_t shentsize = rd_u16(buf + 58);
    uint16_t shnum = rd_u16(buf + 60);
    if (shentsize < 64 || shnum == 0 || shoff > len) return 0;
    if ((uint64_t)shnum * (uint64_t)shentsize > len - shoff) return 0;
    for (uint16_t i = 0; i < shnum; ++i) {
        const uint8_t* sh = buf + shoff + (size_t)i * shentsize;
        uint32_t sh_type = rd_u32(sh + 4);
        if (sh_type != 2u) continue; // SHT_SYMTAB
        uint64_t sym_off = rd_u64(sh + 24);
        uint64_t sym_size = rd_u64(sh + 32);
        uint32_t str_idx = rd_u32(sh + 40);
        uint64_t sym_entsize = rd_u64(sh + 56);
        if (sym_entsize < 24 || str_idx >= shnum) continue;
        if (sym_off > len || sym_size > len - sym_off) continue;
        const uint8_t* str_sh = buf + shoff + (size_t)str_idx * shentsize;
        if (rd_u32(str_sh + 4) != 3u) continue; // SHT_STRTAB
        uint64_t str_off = rd_u64(str_sh + 24);
        uint64_t str_size = rd_u64(str_sh + 32);
        if (str_off > len || str_size > len - str_off) continue;
        const char* strtab = (const char*)(buf + str_off);
        size_t count = (size_t)(sym_size / sym_entsize);
        for (size_t s = 0; s < count; ++s) {
            const uint8_t* sym = buf + sym_off + s * (size_t)sym_entsize;
            uint32_t st_name = rd_u32(sym + 0);
            uint8_t st_info = sym[4];
            uint16_t st_shndx = rd_u16(sym + 6);
            if ((st_info >> 4) != 1u || st_shndx == 0u) continue; // STB_GLOBAL && defined
            if ((uint64_t)st_name >= str_size) continue;
            const char* name = strtab + st_name;
            size_t max_len = (size_t)(str_size - st_name);
            if (strnlen(name, max_len) < max_len && strcmp(name, "main") == 0) return 1;
        }
    }
    return 0;
}

static int buffer_has_main_llvm(const uint8_t* buf, size_t len) {
    if (!buf || len < 16) return 0;
    const char* pat = "define i64 @main(";
    size_t plen = strlen(pat);
    if (len < plen) return 0;
    for (size_t i = 0; i <= len - plen; ++i) {
        if (buf[i] == 'd' && memcmp(buf + i, pat, plen) == 0) return 1;
    }
    return 0;
}

static int argv0_is_shlite(const char* argv0) {
    if (!argv0) return 0;
    const char* base = strrchr(argv0, '/');
    base = base ? (base + 1) : argv0;
    return strcmp(base, "noqeri-shlite") == 0;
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
    if (ll == -970) {
        int64_t sl = nqNativeMainDispatch(9, (const uint8_t*)sample, slen, out, cap);
        int ok = (sl > 4 && out[0] == 0x7f && out[1] == 'E' && out[2] == 'L' && out[3] == 'F');
        free(out);
        if (!ok) { fprintf(stderr, "selftest: standalone shlite elf64 failed (%lld)\n", (long long)sl); return 1; }
        printf("noqeri selfhost shlite selftest passed (elf=%lldB)\n", (long long)sl);
        return 0;
    }
    if (ll <= 0) { free(out); fprintf(stderr, "selftest: llvm emitter failed (%lld)\n", (long long)ll); return 1; }
    int64_t wg = nqNativeMainDispatch(3, (const uint8_t*)sample, slen, out, cap);
    if (wg <= 0) { free(out); fprintf(stderr, "selftest: spark wgsl failed (%lld)\n", (long long)wg); return 1; }
    int64_t rv = nqNativeMainDispatch(4, (const uint8_t*)sample, slen, out, cap);
    if (rv < 0) { free(out); fprintf(stderr, "selftest: rev verify failed (%lld)\n", (long long)rv); return 1; }
    int64_t sw = nqNativeMainDispatch(5, (const uint8_t*)sample, slen, out, cap);
    if (sw < 0) { free(out); fprintf(stderr, "selftest: swarm plan failed (%lld)\n", (long long)sw); return 1; }
    int64_t sl = nqNativeMainDispatch(9, (const uint8_t*)sample, slen, out, cap);
    free(out);
    if (sl != -905 && sl <= 0) { fprintf(stderr, "selftest: shlite elf64 failed (%lld)\n", (long long)sl); return 1; }
    return 0;
}

static int run_build_exe(int argc, char** argv, int arg_start, const char* force_out, int shlite_default) {
    int freestanding = 0, use_static = 0, bench_timed = 0, use_llvm = 0, use_rev = 0;
    int allow_unsafe = 0, use_shlite = shlite_default, debug_mode = 0;
    const char* src_path = NULL;
    const char* out_path = force_out;
    for (int i = arg_start; i < argc; ++i) {
        if (strcmp(argv[i], "--freestanding") == 0) freestanding = 1;
        else if (strcmp(argv[i], "--static") == 0) use_static = 1;
        else if (strcmp(argv[i], "--bench-timed") == 0) bench_timed = 1;
        else if (strcmp(argv[i], "--rev") == 0) use_rev = 1;
        else if (strcmp(argv[i], "--unsafe") == 0) allow_unsafe = 1;
        else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-O0") == 0) debug_mode = 1;
        else if (strcmp(argv[i], "--profile=shlite") == 0) use_shlite = 1;
        else if (strcmp(argv[i], "--backend=llvm") == 0) use_llvm = 1;
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (argv[i][0] != '-') {
            if (!src_path) src_path = argv[i];
            else if (!out_path) out_path = argv[i];
        }
    }
    if (!src_path || !out_path) {
        fprintf(stderr, "usage: %s build-exe [--freestanding] [--static] [--rev] [--unsafe] [--profile=shlite] [--backend=llvm] [--bench-timed] <source.noqeri> [-o <out>|<out>]\n", argv[0]);
        return 2;
    }
    if (use_shlite && use_llvm) {
        fprintf(stderr, "noqeri native compiler: SHLite profile does not use the LLVM backend\n");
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

    int flags = (allow_unsafe ? 256 : 0) | (debug_mode ? 512 : 0);
    if ((use_llvm || use_shlite) && !nqNativeMainDispatch) { free(buf); free(src); return 1; }
    int64_t written = 0;
    if (use_llvm) {
        written = nqNativeMainDispatch(2 + flags, src, src_len, buf, out_cap);
    } else if (use_shlite) {
        written = nqNativeMainDispatch(9 + flags, src, src_len, buf, out_cap);
    } else if (nqNativeMainDispatch) {
        written = nqNativeMainDispatch(6 + flags, src, src_len, buf, out_cap);
        if (written == -905 && !allow_unsafe) {
            written = nqNativeMainCompile(src, src_len, buf, out_cap);
        }
    } else {
        written = nqNativeMainCompile(src, src_len, buf, out_cap);
    }
    free(src);
    if (written <= 0) {
        fprintf(stderr, "noqeri native compiler: build failed (%lld)\n", (long long)written);
        free(buf);
        return 1;
    }
    int has_main = use_llvm
        ? buffer_has_main_llvm(buf, (size_t)written)
        : buffer_has_main_elf64(buf, (size_t)written);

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
            const char* link_argv[16];
            int k = 0;
            link_argv[k++] = "gcc";
            link_argv[k++] = "-nostdlib";
            link_argv[k++] = "-static";
            link_argv[k++] = "-Wl,--gc-sections,-s";
            link_argv[k++] = "-o";
            link_argv[k++] = out_path;
            link_argv[k++] = tmp_file;
            link_argv[k++] = start_s;
            link_argv[k] = NULL;
            rc = run_argv(link_argv);
            remove(start_s);
        }
    } else {
        char rt_path[4096];
        if (!find_app_rt_path(rt_path, sizeof(rt_path))) {
            fprintf(stderr, "noqeri native compiler: cannot locate Runtime/native/selfhost_app_rt.c (set NOQERI_ROOT)\n");
            remove(tmp_file);
            return 1;
        }
        const char* link_argv[24];
        int k = 0;
        link_argv[k++] = use_llvm ? "clang" : "gcc";
        link_argv[k++] = use_llvm ? "-O3" : "-O2";
        link_argv[k++] = "-Wl,-z,noexecstack";
        if (has_main) link_argv[k++] = "-DNQ_APP_NO_MAIN";
        if (bench_timed) link_argv[k++] = "-DNQ_APP_BENCH_TIMED";
        if (use_static) link_argv[k++] = "-static";
        if (use_rev) link_argv[k++] = "-DNQ_REV_ENABLED";
        link_argv[k++] = tmp_file;
        link_argv[k++] = rt_path;
        link_argv[k++] = "-lpthread";
        link_argv[k++] = "-lm";
        link_argv[k++] = "-o";
        link_argv[k++] = out_path;
        link_argv[k] = NULL;
        rc = run_argv(link_argv);
    }
    remove(tmp_file);
    return (rc == 0) ? 0 : 1;
}

static int run_run_cmd(int argc, char** argv, int arg_start, int shlite_default) {
    char tmp_exe[] = "/tmp/nq_run_XXXXXX";
    int fd = mkstemp(tmp_exe);
    if (fd < 0) return 1;
    close(fd);
    int brc = run_build_exe(argc, argv, arg_start, tmp_exe, shlite_default);
    if (brc != 0) { remove(tmp_exe); return brc; }
    const char* run_args[2];
    run_args[0] = tmp_exe;
    run_args[1] = NULL;
    int rc = run_argv(run_args);
    remove(tmp_exe);
    return rc;
}

static int compile_to_object_mode(int dispatch_mode, int fallback_arm64, int fallback_unsafe_default,
                                  const uint8_t* src, size_t src_len, const char* out_path) {
    size_t out_cap = 16u * 1024u * 1024u;
    uint8_t* out = (uint8_t*)malloc(out_cap);
    if (!out) return 1;
    int64_t written = -905;
    if (nqNativeMainDispatch) {
        written = nqNativeMainDispatch(dispatch_mode, src, src_len, out, out_cap);
    }
    if (written == -905 && (dispatch_mode % 16 == 6 || dispatch_mode % 16 == 7) &&
        ((dispatch_mode / 256) % 2 == 1 || fallback_unsafe_default)) {
        written = fallback_arm64
            ? nqNativeMainCompileArm64(src, src_len, out, out_cap)
            : nqNativeMainCompile(src, src_len, out, out_cap);
    }
    if (written < 0) {
        fprintf(stderr, "noqeri native compiler: compilation failed with status %lld\n", (long long)written);
        free(out);
        return 1;
    }
    FILE* of = fopen(out_path, "wb");
    if (!of) {
        fprintf(stderr, "noqeri native compiler: cannot write %s\n", out_path);
        free(out);
        return 1;
    }
    fwrite(out, 1, (size_t)written, of);
    fclose(of);
    fprintf(stderr, "Wrote native ELF64 object: %s (%lld bytes)\n", out_path, (long long)written);
    free(out);
    return 0;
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
    int shlite_default = argv0_is_shlite(argc > 0 ? argv[0] : NULL);

    if (sira_argv0_is_sira(argc > 0 ? argv[0] : NULL)) {
        return run_sira_cli(argc, argv, 1, shlite_default);
    }

    if (argc >= 2 && strcmp(argv[1], "--version") == 0) {
        printf("noqeri 0.1.6 (%s)\n", shlite_default ? "shlite-nir" : "selfhost-nir");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "targets") == 0) {
        printf("x86_64-linux-gnu\nx86_64-unknown-none\naarch64-linux-gnu\naarch64-unknown-none\ncortex-m0plus\ncortex-m4\nriscv32\nllvm-ir\nwgsl\nshlite\n");
        return 0;
    }
    if (argc >= 2 && (strcmp(argv[1], "--selftest") == 0 || strcmp(argv[1], "selftest") == 0)) {
        return run_selftest();
    }

    int idx = 1;
    int shlite_mode = shlite_default;
    if (idx < argc && strcmp(argv[idx], "shlite") == 0) {
        shlite_mode = 1;
        idx++;
    }

    if (idx >= argc) {
        fprintf(stderr, "usage: %s [shlite] <check|compile|compile-arm64|compile-llvm|compute-wgsl|build-exe|run|sira|build|test|package|rev|swarm|compile-manifest> ...\n", argv[0]);
        return 2;
    }

    const char* cmd = argv[idx];
    if (strcmp(cmd, "sira") == 0) {
        return run_sira_cli(argc, argv, idx + 1, shlite_mode);
    }
    if (strcmp(cmd, "new") == 0 || strcmp(cmd, "init") == 0 || strcmp(cmd, "build") == 0 ||
        strcmp(cmd, "test") == 0 || strcmp(cmd, "package") == 0 || strcmp(cmd, "clean") == 0 ||
        strcmp(cmd, "doctor") == 0 || strcmp(cmd, "add") == 0 || strcmp(cmd, "remove") == 0 ||
        strcmp(cmd, "tree") == 0 || strcmp(cmd, "update") == 0 || strcmp(cmd, "fetch") == 0 ||
        strcmp(cmd, "install") == 0 || strcmp(cmd, "uninstall") == 0) {
        return run_sira_cli(argc, argv, idx, shlite_mode);
    }
    if (strcmp(cmd, "rev") == 0 && idx + 1 < argc && strcmp(argv[idx + 1], "selftest") == 0) {
        uint8_t dummy = 0;
        int64_t rc = nqNativeMainDispatch(10, &dummy, 1, NULL, 0);
        if (rc < 0) {
            fprintf(stderr, "noqeri rev selftest failed (%lld)\n", (long long)rc);
            return 1;
        }
        printf("rev selftest passed (sha256+chacha20-poly1305+hmac+nqrev3+ring)\n");
        return 0;
    }
    if (strcmp(cmd, "rev") == 0 && idx + 3 < argc &&
        (strcmp(argv[idx + 1], "record") == 0 || strcmp(argv[idx + 1], "replay") == 0)) {
        setenv("NOQERI_REV_MODE", argv[idx + 1], 1);
        setenv("NOQERI_REV_TRACE", argv[idx + 2], 1);
        execvp(argv[idx + 3], &argv[idx + 3]);
        perror("rev execvp");
        return 127;
    }

    if (strcmp(cmd, "build-exe") == 0) {
        return run_build_exe(argc, argv, idx + 1, NULL, shlite_mode);
    }
    if (strcmp(cmd, "run") == 0) {
        if ((idx + 1 >= argc || argv[idx + 1][0] == '-') && sira_file_exists("project.nqon")) {
            return run_sira_cli(argc, argv, idx, shlite_mode);
        }
        return run_run_cmd(argc, argv, idx + 1, shlite_mode);
    }

    // Parse common options (--unsafe, --profile=shlite, --debug/-O0) for non-manifest single-file commands.
    int allow_unsafe = 0;
    int debug_mode = 0;
    int json_mode = 0;
    int check_only = 0;
    const char* pos[8];
    int npos = 0;
    for (int i = idx + 1; i < argc; ++i) {
        if (strcmp(argv[i], "--unsafe") == 0) allow_unsafe = 1;
        else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-O0") == 0) debug_mode = 1;
        else if (strcmp(argv[i], "--json") == 0) json_mode = 1;
        else if (strcmp(argv[i], "--check") == 0) check_only = 1;
        else if (strcmp(argv[i], "--profile=shlite") == 0) shlite_mode = 1;
        else if (npos < 8) pos[npos++] = argv[i];
    }
    int flags = (allow_unsafe ? 256 : 0) | (debug_mode ? 512 : 0);

    if (strcmp(cmd, "fmt") == 0) {
        if (npos < 1) {
            fprintf(stderr, "usage: %s fmt [--check] <source.noqeri>\n", argv[0]);
            return 2;
        }
        size_t slen = 0;
        uint8_t* src = read_single_file(pos[0], &slen);
        if (!src || slen == 0) {
            fprintf(stderr, "noqeri fmt: empty or unreadable input %s\n", pos[0]);
            free(src);
            return 1;
        }
        size_t out_cap = slen * 2u + 4096u;
        uint8_t* out = (uint8_t*)malloc(out_cap);
        if (!out) { free(src); return 1; }
        int64_t written = nqNativeMainDispatch(14, src, slen, out, out_cap);
        if (written <= 0) {
            fprintf(stderr, "noqeri fmt failed (%lld) on %s\n", (long long)written, pos[0]);
            free(src);
            free(out);
            return 1;
        }
        int same = ((size_t)written == slen && memcmp(src, out, slen) == 0);
        if (check_only) {
            free(src);
            free(out);
            if (!same) {
                fprintf(stderr, "fmt check failed: %s is not formatted\n", pos[0]);
                return 1;
            }
            printf("fmt check ok: %s\n", pos[0]);
            return 0;
        }
        if (!same) {
            FILE* wf = fopen(pos[0], "wb");
            if (!wf) { free(src); free(out); return 1; }
            fwrite(out, 1, (size_t)written, wf);
            fclose(wf);
        }
        free(src);
        free(out);
        printf("formatted: %s\n", pos[0]);
        return 0;
    }

    if (strcmp(cmd, "continuity") == 0 && npos >= 1 && strcmp(pos[0], "selftest") == 0) {
        int64_t rc = nqNativeMainDispatch(12, NULL, 0, NULL, 0);
        if (rc != 0) {
            fprintf(stderr, "continuity selftest failed (%lld)\n", (long long)rc);
            return 1;
        }
        if (json_mode) printf("{\"status\":\"ok\",\"roc\":\"ok\",\"lse\":\"ok\",\"tib\":\"ok\",\"manifest\":\"NQCT1\"}\n");
        else printf("continuity selftest passed (roc+lse+tib+nqct1)\n");
        return 0;
    }

    if (strcmp(cmd, "continuity") == 0 && npos >= 2 && strcmp(pos[0], "explain") == 0) {
        const char* code = pos[1];
        if (strstr(code, "ROC") || strcmp(code, "-975") == 0) {
            printf("NQR-ROC1002 (-975): Resource & Operational Contract violation.\n"
                   "  Cause: Program or transitive callee performs an effect or foreign capability not permitted by @roc(caps=...).\n"
                   "  Fix:   Declare the required capability in // @roc(caps=...) or remove the unauthorized effect call.\n");
            return 0;
        }
        if (strstr(code, "LSE") || strcmp(code, "-976") == 0) {
            printf("NQR-LSE1003 (-976): Live State Evolution violation.\n"
                   "  Cause: Versioned record evolution has incompatible type change, narrowing, or new field without default/migration.\n"
                   "  Fix:   Provide a field default (= val) or an explicit // @lse(migrate=true) migration.\n");
            return 0;
        }
        if (strstr(code, "TIB") || strcmp(code, "-977") == 0) {
            printf("NQR-TIB1004 (-977): Typed Interoperability Boundary violation.\n"
                   "  Cause: Foreign extern C ABI declaration uses variadic args (...) or pointer/slice parameter without @tib(own=...) direction.\n"
                   "  Fix:   Annotate with // @tib(own=borrowed|owned|transferred, caps=...) and avoid variadic C signatures.\n");
            return 0;
        }
        fprintf(stderr, "unknown continuity diagnostic: %s\n", code);
        return 1;
    }

    if (strcmp(cmd, "check") == 0 || strcmp(cmd, "rev") == 0 || strcmp(cmd, "swarm") == 0 || strcmp(cmd, "continuity") == 0) {
        const char* path = NULL;
        int is_cont_inspect = 0;
        int is_cont_verify = 0;
        if (strcmp(cmd, "rev") == 0 && npos >= 2 && strcmp(pos[0], "verify") == 0) {
            path = pos[1];
        } else if (strcmp(cmd, "continuity") == 0 && npos >= 2 &&
                   (strcmp(pos[0], "inspect") == 0 || strcmp(pos[0], "check") == 0 || strcmp(pos[0], "verify") == 0)) {
            path = pos[1];
            is_cont_inspect = strcmp(pos[0], "inspect") == 0;
            is_cont_verify = strcmp(pos[0], "verify") == 0;
        } else if (npos >= 1) {
            path = pos[0];
        }
        if (!path) return 2;
        size_t slen = 0;
        uint8_t* src = read_single_file(path, &slen);
        if (!src || slen == 0) {
            fprintf(stderr, "noqeri native compiler: empty or unreadable input %s\n", path);
            free(src);
            return 1;
        }
        int base_mode = (strcmp(cmd, "check") == 0) ? (shlite_mode ? 8 : 1) :
            (strcmp(cmd, "rev") == 0 ? 4 : (strcmp(cmd, "continuity") == 0 ? 13 : 5));
        int64_t res = nqNativeMainDispatch(base_mode + flags, src, slen, NULL, 0);
        free(src);
        if (res < 0) {
            if (res == -975) {
                fprintf(stderr, "error[NQR-ROC1002]: Resource & Operational Contract violation (%lld) in %s\n"
                                "  hint: observed or transitive call-graph effect exceeds @roc(caps=...); run `continuity explain NQR-ROC1002`\n",
                        (long long)res, path);
            } else if (res == -976) {
                fprintf(stderr, "error[NQR-LSE1003]: Live State Evolution violation (%lld) in %s\n"
                                "  hint: incompatible schema transition or missing default without // @lse(migrate=true); run `continuity explain NQR-LSE1003`\n",
                        (long long)res, path);
            } else if (res == -977) {
                fprintf(stderr, "error[NQR-TIB1004]: Typed Interoperability Boundary violation (%lld) in %s\n"
                                "  hint: extern pointer/slice missing // @tib(own=borrowed|owned|transferred) or variadic ABI; run `continuity explain NQR-TIB1004`\n",
                        (long long)res, path);
            } else {
                fprintf(stderr, "noqeri %s failed (%lld) on %s\n", cmd, (long long)res, path);
            }
            return 1;
        }
        if (base_mode == 8) printf("check succeeded: \"%s\" profile=shlite backend=selfhost-nir\n", path);
        else if (base_mode == 1) printf("check succeeded: \"%s\" backend=selfhost-nir leash=ok loom=ok rev=ok continuity=ok\n", path);
        else if (base_mode == 4) printf("rev verified: \"%s\" effects=%lld\n", path, (long long)res);
        else if (base_mode == 13) {
            if (json_mode) {
                printf("{\"file\":\"%s\",\"status\":\"ok\",\"caps\":\"0x%llx\",\"roc\":\"ok\",\"lse\":\"ok\",\"tib\":\"ok\",\"strict\":%s}\n",
                       path, (long long)res, is_cont_verify ? "true" : "false");
            } else if (is_cont_inspect) {
                printf("continuity inspect: \"%s\" caps=0x%llx roc=ok lse=ok tib=ok\n", path, (long long)res);
            } else {
                printf("continuity %s: \"%s\" caps=0x%llx roc=ok lse=ok tib=ok\n",
                       is_cont_verify ? "verify" : "check", path, (long long)res);
            }
        }
        else printf("swarm plan: \"%s\" kernels=%lld\n", path, (long long)res);
        return 0;
    }

    if (strcmp(cmd, "compile-llvm") == 0 || strcmp(cmd, "compute-wgsl") == 0 || strcmp(cmd, "emit-c") == 0) {
        if (npos < 2) return 2;
        size_t slen = 0;
        uint8_t* src = read_single_file(pos[0], &slen);
        if (!src || slen == 0) { free(src); return 1; }
        size_t out_cap = 8u * 1024u * 1024u;
        uint8_t* out = (uint8_t*)malloc(out_cap);
        if (!out) { free(src); return 1; }
        int base_mode = strcmp(cmd, "compile-llvm") == 0 ? 2 : (strcmp(cmd, "compute-wgsl") == 0 ? 3 : 11);
        int64_t written = nqNativeMainDispatch(base_mode + flags, src, slen, out, out_cap);
        free(src);
        if (written <= 0) {
            fprintf(stderr, "noqeri %s failed (%lld)\n", cmd, (long long)written);
            free(out);
            return 1;
        }
        FILE* of = fopen(pos[1], "wb");
        if (!of) { free(out); return 1; }
        fwrite(out, 1, (size_t)written, of);
        fclose(of);
        free(out);
        return 0;
    }

    if ((strcmp(cmd, "compile-manifest") == 0 || strcmp(cmd, "compile-manifest-arm64") == 0) && npos >= 3) {
        int arm64 = strcmp(cmd, "compile-manifest-arm64") == 0;
        size_t src_len = 0;
        uint8_t* src = bundle_manifest(pos[0], pos[1], &src_len);
        if (!src || src_len == 0) {
            fprintf(stderr, "noqeri native compiler: empty or unreadable manifest %s\n", pos[1]);
            free(src);
            return 1;
        }
        int base_mode = arm64 ? 7 : 6;
        // Compiler selfhost sources use internal pointer intrinsics during bootstrap.
        int rc = compile_to_object_mode(base_mode + 256, arm64, 1, src, src_len, pos[2]);
        free(src);
        return rc;
    }

    if ((strcmp(cmd, "compile") == 0 || strcmp(cmd, "compile-arm64") == 0) && npos >= 2) {
        int arm64 = strcmp(cmd, "compile-arm64") == 0;
        if (shlite_mode && arm64) {
            fprintf(stderr, "noqeri shlite: arm64 target is not yet supported under SHLite\n");
            return 2;
        }
        size_t src_len = 0;
        uint8_t* src = read_single_file(pos[0], &src_len);
        if (!src || src_len == 0) {
            fprintf(stderr, "noqeri native compiler: empty or unreadable input %s\n", pos[0]);
            free(src);
            return 1;
        }
        int base_mode = shlite_mode ? 9 : (arm64 ? 7 : 6);
        int rc = compile_to_object_mode(base_mode + flags, arm64, allow_unsafe, src, src_len, pos[1]);
        free(src);
        return rc;
    }

    fprintf(stderr,
            "usage:\n  %s --version | targets | --selftest\n"
            "  %s [shlite] check [--unsafe] <source.noqeri>\n"
            "  %s [shlite] compile [--unsafe] <source.noqeri> <out.o>\n"
            "  %s compile-arm64 [--unsafe] <source.noqeri> <out.o>\n"
            "  %s compile-llvm [--unsafe] <source.noqeri> <out.ll>\n"
            "  %s compute-wgsl [--unsafe] <source.noqeri> <out.wgsl>\n"
            "  %s [shlite] build-exe [--freestanding] [--static] [--rev] [--unsafe] [--profile=shlite] [--backend=llvm] <src.noqeri> -o <exe>\n"
            "  %s [shlite] run [--unsafe] <source.noqeri>\n"
            "  %s rev verify <source.noqeri>\n"
            "  %s compile-manifest <root> <manifest> <out.o>\n",
            argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
    return 2;
}
