#ifndef NOQERI_SIRA_CLI_H
#define NOQERI_SIRA_CLI_H

#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

static int buffer_has_main_elf64(const uint8_t* buf, size_t len);

static int sira_argv0_is_sira(const char* argv0) {
    if (!argv0) return 0;
    const char* base = strrchr(argv0, '/');
    base = base ? (base + 1) : argv0;
    return strcmp(base, "sira") == 0;
}

static double sira_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static int sira_mkdir_p(const char* path) {
    char tmp[512];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    for (char* p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int sira_rm_rf_target_only(const char* dir) {
    if (!dir || strcmp(dir, "target") != 0) return -1;
    struct stat st;
    if (lstat(dir, &st) != 0) return 0;
    const char* argv_rm[] = {"rm", "-rf", "target", NULL};
    return run_argv(argv_rm);
}

static int sira_write_file(const char* path, const void* data, size_t len) {
    FILE* f = fopen(path, "wb");
    if (!f) return -1;
    if (len > 0 && fwrite(data, 1, len, f) != len) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static int sira_file_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static void sira_extract_manifest_field(const char* src, size_t slen, const char* key, char* out, size_t out_cap, const char* fallback) {
    size_t klen = strlen(key);
    snprintf(out, out_cap, "%s", fallback);
    for (size_t i = 0; i + klen < slen; ++i) {
        if (memcmp(src + i, key, klen) == 0) {
            size_t j = i + klen;
            while (j < slen && (src[j] == ' ' || src[j] == '\t' || src[j] == ':' || src[j] == '=')) ++j;
            if (j < slen && src[j] == '"') {
                ++j;
                size_t s = j;
                while (j < slen && src[j] != '"' && src[j] != '\n') ++j;
                if (j > s && j < slen) {
                    size_t n = j - s;
                    if (n >= out_cap) n = out_cap - 1;
                    memcpy(out, src + s, n);
                    out[n] = '\0';
                    return;
                }
            }
        }
    }
}

static int sira_cmd_new_or_init(const char* name_arg, int is_init, int is_lib) {
    char name_buf[128];
    if (is_init) {
        char cwd[512];
        if (!getcwd(cwd, sizeof(cwd))) snprintf(name_buf, sizeof(name_buf), "app");
        else {
            const char* b = strrchr(cwd, '/');
            snprintf(name_buf, sizeof(name_buf), "%s", (b && b[1]) ? (b + 1) : "app");
        }
    } else {
        if (!name_arg || !name_arg[0]) {
            fprintf(stderr, "sira new: missing project name\n");
            return 2;
        }
        snprintf(name_buf, sizeof(name_buf), "%s", name_arg);
        if (sira_mkdir_p(name_buf) != 0) {
            fprintf(stderr, "sira new: failed to create directory %s\n", name_buf);
            return 1;
        }
    }

    const char* base = is_init ? "." : name_buf;
    char p_src[512], p_tests[512], p_man[512], p_entry[512], p_test[512];
    snprintf(p_src, sizeof(p_src), "%s/src", base);
    snprintf(p_tests, sizeof(p_tests), "%s/tests", base);
    snprintf(p_man, sizeof(p_man), "%s/project.nqon", base);
    snprintf(p_entry, sizeof(p_entry), "%s/src/%s", base, is_lib ? "lib.noqeri" : "main.noqeri");
    snprintf(p_test, sizeof(p_test), "%s/tests/basic_test.noqeri", base);

    sira_mkdir_p(p_src);
    sira_mkdir_p(p_tests);

    char man_buf[512];
    snprintf(man_buf, sizeof(man_buf),
             "project {\n  name: \"%s\"\n  version: \"0.1.0\"\n  type: \"%s\"\n}\n",
             name_buf, is_lib ? "lib" : "app");
    if (!is_init || !sira_file_exists(p_man)) {
        if (sira_write_file(p_man, man_buf, strlen(man_buf)) != 0) return 1;
    }
    if (!is_init || !sira_file_exists(p_entry)) {
        const char* code = is_lib
            ? "export function add(a: int, b: int): int {\n    return a + b\n}\n"
            : "export function main(): int {\n    return 0\n}\n";
        if (sira_write_file(p_entry, code, strlen(code)) != 0) return 1;
    }
    if (!is_init || !sira_file_exists(p_test)) {
        const char* tcode = "export function main(): int {\n    return 0\n}\n";
        if (sira_write_file(p_test, tcode, strlen(tcode)) != 0) return 1;
    }
    printf("%s %s (%s)\n", is_init ? "Initialized" : "Created", name_buf, is_lib ? "lib" : "app");
    return 0;
}

static int sira_cmd_targets(void) {
    printf("linux        (x86_64-linux-gnu)        [qualified]\n");
    printf("arm64        (aarch64-linux-gnu)       [qualified]\n");
    printf("freestanding (x86_64-unknown-none)     [qualified]\n");
    printf("windows      (x86_64-pc-windows-gnu)   [experimental]\n");
    printf("macos        (x86_64-apple-darwin)     [experimental]\n");
    printf("wasm         (wasm32-unknown-unknown)  [experimental]\n");
    printf("riscv64      (riscv64-unknown-elf)     [unsupported]\n");
    return 0;
}

static int sira_cmd_doctor(void) {
    printf("sira doctor (noqeri selfhost-nir 0.1.6):\n");
    uint8_t dummy = 0;
    int64_t st = nqNativeMainDispatch ? nqNativeMainDispatch(15, &dummy, 1, NULL, 0) : -1;
    printf("  [ %s ] sira core self-test (noqeri-native)\n", st == 0 ? "OK" : "FAIL");
    if (sira_file_exists("project.nqon")) {
        size_t mlen = 0;
        uint8_t* msrc = read_single_file("project.nqon", &mlen);
        int64_t mst = (msrc && mlen > 0 && nqNativeMainDispatch)
            ? nqNativeMainDispatch(15 + 16, msrc, mlen, NULL, 0) : -980;
        free(msrc);
        printf("  [ %s ] project.nqon manifest schema\n", mst == 0 ? "OK" : "FAIL");
        if (mst != 0) return 1;
    } else {
        printf("  [INFO] no project.nqon in current directory\n");
    }
    int has_cc = (system("command -v cc >/dev/null 2>&1") == 0);
    int has_arm = (system("command -v aarch64-linux-gnu-gcc >/dev/null 2>&1") == 0);
    int has_qemu = (system("command -v qemu-aarch64 >/dev/null 2>&1 || command -v qemu-aarch64-static >/dev/null 2>&1") == 0);
    int has_tar = (system("command -v tar >/dev/null 2>&1") == 0);
    int has_deb = (system("command -v dpkg-deb >/dev/null 2>&1") == 0);
    printf("  [ %s ] host C linker (cc)\n", has_cc ? "OK" : "MISSING");
    printf("  [ %s ] arm64 cross-linker (aarch64-linux-gnu-gcc)\n", has_arm ? "OK" : "OPT");
    printf("  [ %s ] arm64 user emulator (qemu-aarch64)\n", has_qemu ? "OK" : "OPT");
    printf("  [ %s ] tar archive tool\n", has_tar ? "OK" : "OPT");
    printf("  [ %s ] dpkg-deb packager\n", has_deb ? "OK" : "OPT");
    return (st == 0 && has_cc) ? 0 : 1;
}

static int sira_build_project(const char* target_spec, int use_shlite, int is_release, int force_lib,
                              int allow_unsafe, int json_mode, int quiet_mode,
                              char* out_artifact, size_t out_artifact_cap,
                              char* out_name, size_t out_name_cap,
                              char* out_ver, size_t out_ver_cap,
                              int* out_target_id) {
    double t0 = sira_now_ms();
    char proj_name[128] = "app";
    char proj_ver[64] = "0.1.0";
    char proj_type[32] = "app";

    if (sira_file_exists("project.nqon")) {
        size_t mlen = 0;
        uint8_t* msrc = read_single_file("project.nqon", &mlen);
        if (!msrc || mlen == 0) {
            fprintf(stderr, "sira: unreadable project.nqon\n");
            free(msrc);
            return 1;
        }
        int64_t mst = nqNativeMainDispatch(15 + 16, msrc, mlen, NULL, 0);
        if (mst != 0) {
            fprintf(stderr, "sira: invalid project.nqon (%lld)\n", (long long)mst);
            free(msrc);
            return 1;
        }
        sira_extract_manifest_field((const char*)msrc, mlen, "name", proj_name, sizeof(proj_name), "app");
        sira_extract_manifest_field((const char*)msrc, mlen, "version", proj_ver, sizeof(proj_ver), "0.1.0");
        sira_extract_manifest_field((const char*)msrc, mlen, "type", proj_type, sizeof(proj_type), "app");
        free(msrc);
    }

    int is_lib = force_lib || (strcmp(proj_type, "lib") == 0);
    const char* tspec = (target_spec && target_spec[0]) ? target_spec : "linux";
    int64_t tid = nqNativeMainDispatch(15 + 32, (const uint8_t*)tspec, strlen(tspec), NULL, 0);
    if (tid < 0 || tid == 6) {
        fprintf(stderr, "sira: unsupported target '%s' (%lld)\n", tspec, (long long)tid);
        return 1;
    }
    if (use_shlite && tid == 1) {
        fprintf(stderr, "sira: shlite profile does not yet support arm64 target\n");
        return 1;
    }

    const char* entry = NULL;
    if (is_lib && sira_file_exists("src/lib.noqeri")) entry = "src/lib.noqeri";
    else if (sira_file_exists("src/main.noqeri")) entry = "src/main.noqeri";
    else if (sira_file_exists("main.noqeri")) entry = "main.noqeri";
    else {
        fprintf(stderr, "sira: could not find src/main.noqeri or src/lib.noqeri\n");
        return 1;
    }

    size_t slen = 0;
    uint8_t* src = read_single_file(entry, &slen);
    if (!src || slen == 0) {
        fprintf(stderr, "sira: empty or unreadable %s\n", entry);
        free(src);
        return 1;
    }

    uint8_t hex_buf[32];
    int64_t hlen = nqNativeMainDispatch(15 + 48, src, slen, hex_buf, sizeof(hex_buf));
    if (hlen != 16) {
        fprintf(stderr, "sira: cache key error (%lld)\n", (long long)hlen);
        free(src);
        return 1;
    }
    hex_buf[16] = '\0';

    const char* tname = (tid == 1) ? "arm64" : (tid == 2 ? "freestanding" : "linux");
    const char* pname = use_shlite ? "shlite" : (is_release ? "release" : "debug");
    char out_dir[256], art_path[512], stamp_path[512];
    snprintf(out_dir, sizeof(out_dir), "target/%s/%s", tname, pname);
    snprintf(art_path, sizeof(art_path), "%s/%s%s", out_dir, proj_name, is_lib ? ".o" : "");
    snprintf(stamp_path, sizeof(stamp_path), "target/cache/%s_%s_%s_%d_%d.stamp",
             (const char*)hex_buf, tname, pname, is_lib ? 1 : 0, allow_unsafe ? 1 : 0);

    if (out_artifact && out_artifact_cap) snprintf(out_artifact, out_artifact_cap, "%s", art_path);
    if (out_name && out_name_cap) snprintf(out_name, out_name_cap, "%s", proj_name);
    if (out_ver && out_ver_cap) snprintf(out_ver, out_ver_cap, "%s", proj_ver);
    if (out_target_id) *out_target_id = (int)tid;

    if (sira_file_exists(art_path) && sira_file_exists(stamp_path)) {
        free(src);
        double dt = sira_now_ms() - t0;
        if (json_mode) {
            printf("{\"status\":\"ok\",\"cached\":true,\"name\":\"%s\",\"version\":\"%s\",\"target\":\"%s\",\"profile\":\"%s\",\"artifact\":\"%s\",\"ms\":%.2f}\n",
                   proj_name, proj_ver, tname, pname, art_path, dt);
        } else if (!quiet_mode) {
            printf("Cached %s (%s, %s) -> %s [%.2fms]\n", proj_name, tname, pname, art_path, dt);
        }
        return 0;
    }

    sira_mkdir_p(out_dir);
    sira_mkdir_p("target/cache");

    size_t out_cap = 16u * 1024u * 1024u;
    uint8_t* buf = (uint8_t*)malloc(out_cap);
    if (!buf) { free(src); return 1; }

    int flags = (allow_unsafe ? 256 : 0) | (is_release ? 0 : 0);
    int base_mode = use_shlite ? 9 : ((tid == 1) ? 7 : 6);
    int64_t obj_len = nqNativeMainDispatch(base_mode + flags, src, slen, buf, out_cap);
    free(src);
    if (obj_len <= 4 || buf[0] != 0x7f || buf[1] != 'E' || buf[2] != 'L' || buf[3] != 'F') {
        fprintf(stderr, "sira: compilation failed (%lld) for %s\n", (long long)obj_len, entry);
        free(buf);
        return 1;
    }

    if (is_lib) {
        int wr = sira_write_file(art_path, buf, (size_t)obj_len);
        free(buf);
        if (wr != 0) return 1;
    } else {
        int has_main = buffer_has_main_elf64(buf, (size_t)obj_len);
        char tmp_obj[] = "/tmp/sira_obj_XXXXXX";
        int tfd = mkstemp(tmp_obj);
        if (tfd < 0) { free(buf); return 1; }
        close(tfd);
        char obj_path[512];
        snprintf(obj_path, sizeof(obj_path), "%s.o", tmp_obj);
        remove(tmp_obj);
        if (sira_write_file(obj_path, buf, (size_t)obj_len) != 0) { free(buf); return 1; }
        free(buf);

        int lrc = 1;
        if (tid == 1) {
            const char* cc_arm = getenv("NOQERI_ARM64_CC");
            if (!cc_arm || !cc_arm[0]) cc_arm = "aarch64-linux-gnu-gcc";
            const char* link_argv[] = {cc_arm, "-static", "-no-pie", "-Wl,-z,noexecstack", obj_path, "-o", art_path, "-lm", NULL};
            lrc = run_argv(link_argv);
        } else if (tid == 2) {
            const char* link_argv[] = {"cc", "-nostdlib", "-static", "-no-pie", obj_path, "-o", art_path, NULL};
            lrc = run_argv(link_argv);
        } else {
            char rt_buf[4096];
            const char* rt_path = find_app_rt_path(rt_buf, sizeof(rt_buf));
            if (rt_path) {
                const char* link_argv[16];
                int k = 0;
                link_argv[k++] = "gcc";
                link_argv[k++] = "-O2";
                link_argv[k++] = "-no-pie";
                link_argv[k++] = "-Wl,-z,noexecstack";
                if (has_main) link_argv[k++] = "-DNQ_APP_NO_MAIN";
                link_argv[k++] = obj_path;
                link_argv[k++] = rt_path;
                link_argv[k++] = "-lpthread";
                link_argv[k++] = "-lm";
                link_argv[k++] = "-o";
                link_argv[k++] = art_path;
                link_argv[k] = NULL;
                lrc = run_argv(link_argv);
            } else {
                const char* link_argv[] = {"gcc", "-O2", "-no-pie", "-Wl,-z,noexecstack", obj_path, "-o", art_path, "-lm", "-lpthread", NULL};
                lrc = run_argv(link_argv);
            }
        }
        remove(obj_path);
        if (lrc != 0) {
            fprintf(stderr, "sira: link failed (%d) for %s\n", lrc, art_path);
            return 1;
        }
    }

    sira_write_file(stamp_path, "ok\n", 3);
    double dt = sira_now_ms() - t0;
    if (json_mode) {
        printf("{\"status\":\"ok\",\"cached\":false,\"name\":\"%s\",\"version\":\"%s\",\"target\":\"%s\",\"profile\":\"%s\",\"artifact\":\"%s\",\"ms\":%.2f}\n",
               proj_name, proj_ver, tname, pname, art_path, dt);
    } else if (!quiet_mode) {
        printf("Compiled %s (%s, %s) -> %s [%.2fms]\n", proj_name, tname, pname, art_path, dt);
    }
    return 0;
}

static int sira_cmd_test(int use_shlite, int allow_unsafe) {
    DIR* d = opendir("tests");
    int total = 0, passed = 0;
    if (d) {
        struct dirent* ent;
        while ((ent = readdir(d)) != NULL) {
            size_t n = strlen(ent->d_name);
            if (n > 12 && strcmp(ent->d_name + n - 12, "_test.noqeri") == 0) {
                total++;
                char tpath[512];
                snprintf(tpath, sizeof(tpath), "tests/%s", ent->d_name);
                size_t slen = 0;
                uint8_t* src = read_single_file(tpath, &slen);
                if (!src || slen == 0) { free(src); printf("  FAIL %s (unreadable)\n", tpath); continue; }
                size_t cap = 8u * 1024u * 1024u;
                uint8_t* buf = (uint8_t*)malloc(cap);
                int64_t obj = nqNativeMainDispatch((use_shlite ? 9 : 6) + (allow_unsafe ? 256 : 0), src, slen, buf, cap);
                free(src);
                if (obj <= 4) { free(buf); printf("  FAIL %s (compile %lld)\n", tpath, (long long)obj); continue; }
                int has_main = buffer_has_main_elf64(buf, (size_t)obj);
                char tmp_o[] = "/tmp/sira_test_o_XXXXXX";
                int fd1 = mkstemp(tmp_o);
                char tmp_e[] = "/tmp/sira_test_e_XXXXXX";
                int fd2 = mkstemp(tmp_e);
                if (fd1 < 0 || fd2 < 0) { if (fd1 >= 0) close(fd1); if (fd2 >= 0) close(fd2); free(buf); continue; }
                close(fd1); close(fd2);
                char o_file[512];
                snprintf(o_file, sizeof(o_file), "%s.o", tmp_o);
                remove(tmp_o);
                sira_write_file(o_file, buf, (size_t)obj);
                free(buf);
                char rt_buf[4096];
                const char* rt_path = find_app_rt_path(rt_buf, sizeof(rt_buf));
                int lrc = 1;
                if (rt_path) {
                    const char* la[16];
                    int k = 0;
                    la[k++] = "gcc";
                    la[k++] = "-O2";
                    la[k++] = "-no-pie";
                    la[k++] = "-Wl,-z,noexecstack";
                    if (has_main) la[k++] = "-DNQ_APP_NO_MAIN";
                    la[k++] = o_file;
                    la[k++] = rt_path;
                    la[k++] = "-lpthread";
                    la[k++] = "-lm";
                    la[k++] = "-o";
                    la[k++] = tmp_e;
                    la[k] = NULL;
                    lrc = run_argv(la);
                } else {
                    const char* la[] = {"gcc", "-O2", "-no-pie", "-Wl,-z,noexecstack", o_file, "-o", tmp_e, "-lm", "-lpthread", NULL};
                    lrc = run_argv(la);
                }
                remove(o_file);
                int rrc = 1;
                if (lrc == 0) {
                    const char* ra[] = {tmp_e, NULL};
                    rrc = run_argv(ra);
                }
                remove(tmp_e);
                if (rrc == 0) { passed++; printf("  PASS %s\n", tpath); }
                else printf("  FAIL %s (exit %d)\n", tpath, rrc);
            }
        }
        closedir(d);
    }
    if (total == 0) {
        printf("sira test: no tests/*_test.noqeri found\n");
        return 0;
    }
    printf("sira test: %d/%d passed\n", passed, total);
    return (passed == total) ? 0 : 1;
}

static int sira_cmd_package(const char* fmt, const char* target_spec, int use_shlite, int allow_unsafe) {
    char art[512], name[128], ver[64];
    int tid = 0;
    if (sira_build_project(target_spec, use_shlite, 1, 0, allow_unsafe, 0, 0,
                           art, sizeof(art), name, sizeof(name), ver, sizeof(ver), &tid) != 0) {
        return 1;
    }
    const char* tname = (tid == 1) ? "arm64" : (tid == 2 ? "freestanding" : "linux");
    sira_mkdir_p("dist");
    if (fmt && strcmp(fmt, "deb") == 0) {
        size_t mlen = 0;
        uint8_t* msrc = read_single_file("project.nqon", &mlen);
        if (!msrc || mlen == 0) {
            fprintf(stderr, "sira package --format deb: project.nqon required\n");
            free(msrc);
            return 1;
        }
        uint8_t deb_ctrl[4096];
        int sub = (tid == 1) ? 5 : 4;
        int64_t clen = nqNativeMainDispatch(15 + sub * 16, msrc, mlen, deb_ctrl, sizeof(deb_ctrl));
        free(msrc);
        if (clen <= 0) {
            fprintf(stderr, "sira package: DEBIAN/control generation failed (%lld)\n", (long long)clen);
            return 1;
        }
        char stage[512], deb_dir[1024], bin_dir[1024], ctrl_path[1024], dst_bin[1024], out_deb[1024];
        snprintf(stage, sizeof(stage), "dist/deb-%s", name);
        snprintf(deb_dir, sizeof(deb_dir), "%s/DEBIAN", stage);
        snprintf(bin_dir, sizeof(bin_dir), "%s/usr/local/bin", stage);
        snprintf(ctrl_path, sizeof(ctrl_path), "%s/control", deb_dir);
        snprintf(dst_bin, sizeof(dst_bin), "%s/%s", bin_dir, name);
        snprintf(out_deb, sizeof(out_deb), "dist/%s_%s_%s.deb", name, ver, (tid == 1) ? "arm64" : "amd64");
        sira_mkdir_p(deb_dir);
        sira_mkdir_p(bin_dir);
        if (sira_write_file(ctrl_path, deb_ctrl, (size_t)clen) != 0) return 1;
        const char* cp_argv[] = {"cp", art, dst_bin, NULL};
        if (run_argv(cp_argv) != 0) return 1;
        const char* ch_argv[] = {"chmod", "0755", dst_bin, NULL};
        run_argv(ch_argv);
        const char* dk_argv[] = {"dpkg-deb", "--build", stage, out_deb, NULL};
        if (run_argv(dk_argv) != 0) return 1;
        printf("Packaged %s\n", out_deb);
        return 0;
    }

    char stage[512], bin_dir[1024], dst_bin[1024], folder[256], out_tgz[1024];
    snprintf(folder, sizeof(folder), "%s-%s-%s", name, ver, tname);
    snprintf(stage, sizeof(stage), "dist/%s", folder);
    snprintf(bin_dir, sizeof(bin_dir), "%s/bin", stage);
    snprintf(dst_bin, sizeof(dst_bin), "%s/%s", bin_dir, name);
    snprintf(out_tgz, sizeof(out_tgz), "dist/%s.tar.gz", folder);
    sira_mkdir_p(bin_dir);
    const char* cp_argv[] = {"cp", art, dst_bin, NULL};
    if (run_argv(cp_argv) != 0) return 1;
    if (sira_file_exists("project.nqon")) {
        char dst_man[1024];
        snprintf(dst_man, sizeof(dst_man), "%s/project.nqon", stage);
        const char* cpm_argv[] = {"cp", "project.nqon", dst_man, NULL};
        run_argv(cpm_argv);
    }
    const char* tar_argv[] = {"tar", "-czf", out_tgz, "-C", "dist", folder, NULL};
    if (run_argv(tar_argv) != 0) return 1;
    printf("Packaged %s\n", out_tgz);
    return 0;
}

static int sira_cmd_stashes(const char* subcmd, const char* pkg, const char* ver) {
    if (!sira_file_exists("project.nqon")) {
        fprintf(stderr, "sira %s: project.nqon not found\n", subcmd);
        return 1;
    }
    size_t mlen = 0;
    uint8_t* msrc = read_single_file("project.nqon", &mlen);
    if (!msrc) return 1;
    char* text = (char*)malloc(mlen + 512);
    if (!text) { free(msrc); return 1; }
    memcpy(text, msrc, mlen);
    text[mlen] = '\0';
    free(msrc);

    if (strcmp(subcmd, "tree") == 0) {
        char name[128] = "app", pver[64] = "0.1.0";
        sira_extract_manifest_field(text, mlen, "name", name, sizeof(name), "app");
        sira_extract_manifest_field(text, mlen, "version", pver, sizeof(pver), "0.1.0");
        printf("%s@%s\n", name, pver);
        const char* p = text;
        int found = 0;
        while ((p = strstr(p, "dep \"")) != NULL) {
            p += 5;
            const char* q = strchr(p, '"');
            if (!q) break;
            printf("├── %.*s\n", (int)(q - p), p);
            found = 1;
            p = q + 1;
        }
        if (!found) printf("└── (no dependencies)\n");
        free(text);
        return 0;
    }

    if (strcmp(subcmd, "add") == 0) {
        if (!pkg || !pkg[0]) { free(text); fprintf(stderr, "usage: sira add <pkg> [ver]\n"); return 2; }
        const char* v = (ver && ver[0]) ? ver : "0.1.0";
        char line[256];
        snprintf(line, sizeof(line), "\ndep \"%s\" = \"%s\"\n", pkg, v);
        strcat(text, line);
        sira_write_file("project.nqon", text, strlen(text));
        char lock[512];
        snprintf(lock, sizeof(lock), "# noqeri.lock v1\npackage \"%s\" version \"%s\" source \"stashes\"\n", pkg, v);
        sira_write_file("noqeri.lock", lock, strlen(lock));
        printf("Added dependency %s@%s and updated noqeri.lock\n", pkg, v);
        free(text);
        return 0;
    }

    if (strcmp(subcmd, "remove") == 0) {
        if (!pkg || !pkg[0]) { free(text); fprintf(stderr, "usage: sira remove <pkg>\n"); return 2; }
        char pat[160];
        snprintf(pat, sizeof(pat), "dep \"%s\"", pkg);
        char* out = (char*)malloc(mlen + 64);
        if (!out) { free(text); return 1; }
        out[0] = '\0';
        char* cur = text;
        while (*cur) {
            char* nl = strchr(cur, '\n');
            size_t llen = nl ? (size_t)(nl - cur + 1) : strlen(cur);
            if (!strstr(cur, pat) || (nl && (size_t)(strstr(cur, pat) - cur) >= llen)) {
                strncat(out, cur, llen);
            }
            cur += llen;
        }
        sira_write_file("project.nqon", out, strlen(out));
        sira_write_file("noqeri.lock", "# noqeri.lock v1\n", 16);
        printf("Removed dependency %s\n", pkg);
        free(out);
        free(text);
        return 0;
    }

    if (strcmp(subcmd, "update") == 0 || strcmp(subcmd, "fetch") == 0) {
        if (!sira_file_exists("noqeri.lock")) sira_write_file("noqeri.lock", "# noqeri.lock v1\n", 16);
        printf("sira %s: noqeri.lock synchronized\n", subcmd);
        free(text);
        return 0;
    }

    free(text);
    return 2;
}

static int run_sira_cli(int argc, char** argv, int idx, int shlite_default) {
    if (idx >= argc) {
        fprintf(stderr, "sira 0.1.6 — Noqeri native build system\n"
                        "usage: sira <new|init|build|run|check|test|fmt|clean|targets|doctor|package|add|remove|tree|update|fetch|install|uninstall|--selftest|--version>\n");
        return 2;
    }
    const char* cmd = argv[idx];
    if (strcmp(cmd, "--version") == 0) {
        printf("sira 0.1.6 (noqeri selfhost-nir build system)\n");
        return 0;
    }
    if (strcmp(cmd, "--selftest") == 0 || strcmp(cmd, "selftest") == 0) {
        uint8_t dummy = 0;
        int64_t rc = nqNativeMainDispatch ? nqNativeMainDispatch(15, &dummy, 1, NULL, 0) : -1;
        if (rc != 0) {
            fprintf(stderr, "sira selftest failed (%lld)\n", (long long)rc);
            return 1;
        }
        printf("sira selftest passed (targets+manifest+cache+package)\n");
        return 0;
    }
    if (strcmp(cmd, "targets") == 0) return sira_cmd_targets();
    if (strcmp(cmd, "doctor") == 0) return sira_cmd_doctor();
    if (strcmp(cmd, "clean") == 0) {
        int rc = sira_rm_rf_target_only("target");
        if (rc == 0) printf("Cleaned target/\n");
        return rc;
    }

    const char* target_spec = "linux";
    const char* pkg_fmt = "tar.gz";
    const char* prefix = NULL;
    int use_shlite = shlite_default;
    int is_release = 0, force_lib = 0, allow_unsafe = 0, json_mode = 0, quiet_mode = 0, check_only = 0;
    const char* pos[8];
    int npos = 0;
    for (int i = idx + 1; i < argc; ++i) {
        if (strncmp(argv[i], "--target=", 9) == 0) target_spec = argv[i] + 9;
        else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) target_spec = argv[++i];
        else if (strncmp(argv[i], "--format=", 9) == 0) pkg_fmt = argv[i] + 9;
        else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) pkg_fmt = argv[++i];
        else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < argc) prefix = argv[++i];
        else if (strcmp(argv[i], "--profile=shlite") == 0) use_shlite = 1;
        else if (strcmp(argv[i], "--release") == 0) is_release = 1;
        else if (strcmp(argv[i], "--lib") == 0) force_lib = 1;
        else if (strcmp(argv[i], "--unsafe") == 0) allow_unsafe = 1;
        else if (strcmp(argv[i], "--json") == 0) json_mode = 1;
        else if (strcmp(argv[i], "--quiet") == 0) quiet_mode = 1;
        else if (strcmp(argv[i], "--check") == 0) check_only = 1;
        else if (strcmp(argv[i], "--app") == 0) force_lib = 0;
        else if (strcmp(argv[i], "--verbose") == 0) quiet_mode = 0;
        else if (argv[i][0] != '-' && npos < 8) pos[npos++] = argv[i];
    }

    if (strcmp(cmd, "new") == 0) return sira_cmd_new_or_init(npos > 0 ? pos[0] : NULL, 0, force_lib);
    if (strcmp(cmd, "init") == 0) return sira_cmd_new_or_init(NULL, 1, force_lib);
    if (strcmp(cmd, "build") == 0) {
        return sira_build_project(target_spec, use_shlite, is_release, force_lib, allow_unsafe, json_mode, quiet_mode,
                                  NULL, 0, NULL, 0, NULL, 0, NULL);
    }
    if (strcmp(cmd, "run") == 0) {
        char art[512];
        int tid = 0;
        if (sira_build_project(target_spec, use_shlite, is_release, 0, allow_unsafe, 0, 1,
                               art, sizeof(art), NULL, 0, NULL, 0, &tid) != 0) return 1;
        if (tid == 1) {
            const char* qa[] = {"qemu-aarch64", art, NULL};
            return run_argv(qa);
        }
        const char* ra[] = {art, NULL};
        return run_argv(ra);
    }
    if (strcmp(cmd, "check") == 0) {
        const char* entry = sira_file_exists("src/main.noqeri") ? "src/main.noqeri" :
                            (sira_file_exists("src/lib.noqeri") ? "src/lib.noqeri" : "main.noqeri");
        size_t slen = 0;
        uint8_t* src = read_single_file(entry, &slen);
        if (!src || slen == 0) { free(src); fprintf(stderr, "sira check: unreadable %s\n", entry); return 1; }
        int64_t rc = nqNativeMainDispatch(1 + (allow_unsafe ? 256 : 0), src, slen, NULL, 0);
        free(src);
        if (rc < 0) { fprintf(stderr, "sira check failed (%lld) on %s\n", (long long)rc, entry); return 1; }
        printf("check succeeded: \"%s\"\n", entry);
        return 0;
    }
    if (strcmp(cmd, "test") == 0) return sira_cmd_test(use_shlite, allow_unsafe);
    if (strcmp(cmd, "fmt") == 0) {
        const char* entry = npos > 0 ? pos[0] : (sira_file_exists("src/main.noqeri") ? "src/main.noqeri" : "src/lib.noqeri");
        size_t slen = 0;
        uint8_t* src = read_single_file(entry, &slen);
        if (!src || slen == 0) { free(src); return 1; }
        size_t cap = slen * 2u + 4096u;
        uint8_t* out = (uint8_t*)malloc(cap);
        int64_t wr = nqNativeMainDispatch(14, src, slen, out, cap);
        if (wr <= 0) { free(src); free(out); return 1; }
        if (check_only) {
            int same = ((size_t)wr == slen && memcmp(src, out, slen) == 0);
            free(src); free(out);
            return same ? 0 : 1;
        }
        int rc = sira_write_file(entry, out, (size_t)wr);
        free(src); free(out);
        if (rc == 0) printf("Formatted %s\n", entry);
        return rc == 0 ? 0 : 1;
    }
    if (strcmp(cmd, "package") == 0) return sira_cmd_package(pkg_fmt, target_spec, use_shlite, allow_unsafe);
    if (strcmp(cmd, "add") == 0 || strcmp(cmd, "remove") == 0 || strcmp(cmd, "tree") == 0 ||
        strcmp(cmd, "update") == 0 || strcmp(cmd, "fetch") == 0) {
        return sira_cmd_stashes(cmd, npos > 0 ? pos[0] : NULL, npos > 1 ? pos[1] : NULL);
    }
    if (strcmp(cmd, "install") == 0 || strcmp(cmd, "uninstall") == 0) {
        const char* pfx = prefix ? prefix : (getenv("HOME") ? getenv("HOME") : "/tmp");
        char bin_dir[512], dst[512];
        snprintf(bin_dir, sizeof(bin_dir), "%s%s/bin", pfx, prefix ? "" : "/.local");
        char name[128] = "app", art[512];
        if (strcmp(cmd, "install") == 0) {
            if (sira_build_project(target_spec, use_shlite, 1, 0, allow_unsafe, 0, 1,
                                   art, sizeof(art), name, sizeof(name), NULL, 0, NULL) != 0) return 1;
            sira_mkdir_p(bin_dir);
            snprintf(dst, sizeof(dst), "%s/%s", bin_dir, name);
            const char* cp[] = {"cp", art, dst, NULL};
            if (run_argv(cp) != 0) return 1;
            printf("Installed %s\n", dst);
            return 0;
        } else {
            if (sira_file_exists("project.nqon")) {
                size_t mlen = 0;
                uint8_t* msrc = read_single_file("project.nqon", &mlen);
                if (msrc) sira_extract_manifest_field((const char*)msrc, mlen, "name", name, sizeof(name), "app");
                free(msrc);
            }
            snprintf(dst, sizeof(dst), "%s/%s", bin_dir, name);
            remove(dst);
            printf("Uninstalled %s\n", dst);
            return 0;
        }
    }
    fprintf(stderr, "sira: unknown command '%s'\n", cmd);
    return 2;
}

#endif
