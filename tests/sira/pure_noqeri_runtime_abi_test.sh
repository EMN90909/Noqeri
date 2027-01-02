#!/usr/bin/env bash
# Stage-1 OS & ABI equivalence test for Pure-Noqeri zero-libc runtimes:
# 1. Runtime/noqeri/app_rt.noqeri compiled to ET_REL and linked with a Noqeri app (zero selfhost_app_rt.c)
# 2. Tools/sira/host_pure.noqeri compiled to standalone zero-libc ET_EXEC testing OS file/dir/clock/hash ops
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
COMPILER="${1:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "=== 1. Pure-Noqeri App Runtime (Runtime/noqeri/app_rt.noqeri) ABI & Bounds-Trap Test ==="
"$COMPILER" compile "$ROOT/Runtime/noqeri/app_rt.noqeri" "$TMP/app_rt_pure.o"

cat > "$TMP/pure_app.noqeri" <<'EOF'
export function compute_sum(): int {
    let arr: [int; 4] = [10, 20, 30, 40]
    let total: int = arr[0] + arr[1] + arr[2] + arr[3]
    print(total)
    return total
}
compute_sum()
EOF
"$COMPILER" compile "$TMP/pure_app.noqeri" "$TMP/pure_app.o"

cat > "$TMP/entry_shim.c" <<'EOF'
#include <stdint.h>
extern int64_t noqeri_entry(void);
int main(void) {
    (void)noqeri_entry();
    return 0;
}
EOF
# Link with pure-Noqeri app_rt_pure.o instead of selfhost_app_rt.c!
gcc -O2 -no-pie -z noexecstack "$TMP/entry_shim.c" "$TMP/pure_app.o" "$TMP/app_rt_pure.o" -o "$TMP/pure_app_bin"
OUT="$("$TMP/pure_app_bin" | tr -d '\r\n')"
test "$OUT" = "100" || { echo "FAIL: expected 100 from pure-Noqeri app_rt, got '$OUT'" >&2; exit 1; }

# Verify arena mark/alloc/reset C ABI parity directly against app_rt_pure.o
cat > "$TMP/arena_abi_test.c" <<'EOF'
#include <stdint.h>
#include <stdio.h>
extern uint64_t nq_rt_arena_mark(void);
extern void* nq_rt_arena_alloc(size_t size);
extern void nq_rt_arena_reset(uint64_t mark);
int main(void) {
    uint64_t m = nq_rt_arena_mark();
    uint8_t* p1 = (uint8_t*)nq_rt_arena_alloc(64);
    p1[0] = 77;
    int v = p1[0];
    nq_rt_arena_reset(m);
    uint8_t* p2 = (uint8_t*)nq_rt_arena_alloc(64);
    if (p1 != p2) return 1;
    printf("%d\n", v);
    return 0;
}
EOF
gcc -O2 -no-pie -z noexecstack "$TMP/arena_abi_test.c" "$TMP/app_rt_pure.o" -o "$TMP/arena_oob_bin"
ARENA_OUT="$("$TMP/arena_oob_bin" | tr -d '\r\n')"
test "$ARENA_OUT" = "77" || { echo "FAIL: pure-Noqeri arena mark/alloc/reset mismatch, got '$ARENA_OUT'" >&2; exit 1; }

cat > "$TMP/oob_trap.noqeri" <<'EOF'
function trigger(idx: int): int {
    let a: [int; 3] = [1, 2, 3]
    return a[idx]
}
print(trigger(5))
EOF
"$COMPILER" compile "$TMP/oob_trap.noqeri" "$TMP/oob_trap.o"
gcc -O2 -no-pie -z noexecstack "$TMP/entry_shim.c" "$TMP/oob_trap.o" "$TMP/app_rt_pure.o" -o "$TMP/oob_trap_bin"
rc=0
"$TMP/oob_trap_bin" >/dev/null 2>&1 || rc=$?
test "$rc" -eq 103 || { echo "FAIL: expected exit 103 from pure-Noqeri bounds trap, got $rc" >&2; exit 1; }
echo "PASS: Runtime/noqeri/app_rt.noqeri arena, print, and bounds-trap ABI parity verified (zero selfhost_app_rt.c)"

echo "=== 2. Pure-Noqeri Sira Host OS Layer (Tools/sira/host_pure.noqeri) Zero-Libc Test ==="
cat > "$TMP/host_pure_driver.noqeri" <<'EOF'
export function nqCliMain(argc: i64, argv: **u8): i64 {
    let dir: [u8; 12] = [115 as u8, 117 as u8, 98 as u8, 47 as u8, 110 as u8, 101 as u8, 115 as u8, 116 as u8, 101 as u8, 100 as u8, 0 as u8, 0 as u8]
    let f1: [u8; 16] = [115 as u8, 117 as u8, 98 as u8, 47 as u8, 110 as u8, 101 as u8, 115 as u8, 116 as u8, 101 as u8, 100 as u8, 47 as u8, 97 as u8, 46 as u8, 116 as u8, 0 as u8, 0 as u8]
    let f2: [u8; 16] = [115 as u8, 117 as u8, 98 as u8, 47 as u8, 110 as u8, 101 as u8, 115 as u8, 116 as u8, 101 as u8, 100 as u8, 47 as u8, 98 as u8, 46 as u8, 116 as u8, 0 as u8, 0 as u8]
    let payload: [u8; 6] = [78 as u8, 111 as u8, 113 as u8, 101 as u8, 114 as u8, 105 as u8]
    if nqPureHostMkdirP(&dir[0]) != 0 { return 1 as i64 }
    if nqPureHostWriteFile(&f1[0], &payload[0], 6 as usize) != 0 { return 2 as i64 }
    if nqPureHostFileExists(&f1[0]) != 1 { return 3 as i64 }
    if nqPureHostFileSize(&f1[0]) != 6 as isize { return 4 as i64 }
    if nqPureHostAtomicWriteFile(&f2[0], &payload[0], 6 as usize) != 0 { return 5 as i64 }
    let rbuf: [u8; 16]
    if nqPureHostReadFile(&f2[0], &rbuf[0], 16 as usize) != 6 as isize { return 6 as i64 }
    if rbuf[0] != 78 as u8 || rbuf[5] != 105 as u8 { return 7 as i64 }
    let rbuf1: [u8; 16]
    if nqPureHostReadFile(&f1[0], &rbuf1[0], 16 as usize) != 6 as isize { return 8 as i64 }
    let h1: [u8; 65]
    let h2: [u8; 65]
    if nqSiraSha256Hex(slice(rbuf1, 6 as usize), slice(h1)) != 64 as isize { return 9 as i64 }
    if nqSiraSha256Hex(slice(rbuf, 6 as usize), slice(h2)) != 64 as isize { return 10 as i64 }
    let i: usize = 0 as usize
    while i < 64 as usize {
        if h1[i] != h2[i] { return 11 as i64 }
        i = i + 1 as usize
    }
    let t0: u64 = nqPureHostNowMs()
    if t0 == 0 as u64 { return 12 as i64 }
    let cwd: [u8; 64]
    if nqPureHostCwdName(&cwd[0], 64 as usize) <= 0 as isize { return 13 as i64 }
    return 0 as i64
}
EOF
cp "$ROOT/Compiler/selfhost/rt_pure.noqeri" "$TMP/rt_pure.noqeri"
cp "$ROOT/Tools/sira/cache.noqeri" "$TMP/cache.noqeri"
cp "$ROOT/Tools/sira/host_pure.noqeri" "$TMP/host_pure.noqeri"
cat > "$TMP/host_pure.manifest" <<'EOF'
cache.noqeri
host_pure.noqeri
host_pure_driver.noqeri
EOF
"$COMPILER" compile-manifest-exe --unsafe "$TMP" "$TMP/host_pure.manifest" "$TMP/host_pure_bin"
if readelf -l "$TMP/host_pure_bin" 2>/dev/null | grep -q "INTERP"; then
    echo "FAIL: host_pure_bin should be zero-libc ET_EXEC" >&2
    exit 1
fi
(cd "$TMP" && "$TMP/host_pure_bin")
echo "PASS: Tools/sira/host_pure.noqeri zero-libc OS/FS/clock/hash parity verified"
