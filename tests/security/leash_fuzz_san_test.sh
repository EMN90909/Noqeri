#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
COMPILER="${1:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
SHLITE="${2:-$ROOT/build-selfhost-native/noqeri-shlite}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "[security_test] 1. Safe-by-default enforcement (no implicit --unsafe)"
cat > "$TMP/unsafe_needed.noqeri" <<'EOF'
@abi("C") extern function puts(s: *u8): int
function f(): int {
    let x: int = 42
    let p: *int = &x
    return *p
}
print(f())
EOF
for c in "$COMPILER" "$SHLITE"; do
    if "$c" check "$TMP/unsafe_needed.noqeri" >"$TMP/out" 2>"$TMP/err"; then
        echo "FAIL: $c allowed pointer dereference without unsafe { ... } or --unsafe" >&2
        exit 1
    fi
done
echo "PASS: Both full NIR and SHLite reject unsafe operations by default"

echo "[security_test] 2. Leash & semantic negative tests"
cat > "$TMP/escape.noqeri" <<'EOF'
function bad_escape(): *int {
    let x: int = 7
    unsafe { return &x }
}
print(0)
EOF
if "$COMPILER" check --unsafe "$TMP/escape.noqeri" >/dev/null 2>&1; then
    echo "FAIL: stack pointer escape should be rejected" >&2
    exit 1
fi

cat > "$TMP/use_after_move.noqeri" <<'EOF'
record Box { v: int }
function consume(b: move Box): int { return b.v }
function bad_uam(): int {
    let b: Box
    b.v = 10
    let x: int = consume(b)
    return x + b.v
}
print(bad_uam())
EOF
if "$COMPILER" check "$TMP/use_after_move.noqeri" >/dev/null 2>&1; then
    echo "FAIL: use-after-move should be rejected" >&2
    exit 1
fi
echo "PASS: Leash/semantic safety rejections verified"

echo "[security_test] 3. ASan + UBSan runtime verification"
cat > "$TMP/san_driver.c" <<'EOF'
#include <stdint.h>
#include <stdlib.h>
uint64_t nq_rt_arena_mark(void);
void* nq_rt_arena_alloc(size_t size);
void nq_rt_arena_reset(uint64_t mark_idx);
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res);
int64_t nq_rev_replay_effect(uint64_t sym, int64_t arg, int64_t* out_res);
int main(void) {
    uint64_t m = nq_rt_arena_mark();
    uint8_t* p = (uint8_t*)nq_rt_arena_alloc(256);
    p[0] = 42;
    p[255] = 99;
    nq_rt_arena_reset(m);
    nq_rev_record_effect(1ULL, 2, 3);
    int64_t out = 0;
    nq_rev_replay_effect(1ULL, 2, &out);
    return 0;
}
EOF
gcc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -DNQ_APP_NO_MAIN \
    "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP/san_driver.c" -o "$TMP/san_bin" -lpthread
"$TMP/san_bin"
echo "PASS: ASan + UBSan clean on native app/REV runtime"

echo "[security_test] 4. Compiler crash/hang fuzzing (malformed inputs)"
python3 - "$COMPILER" "$SHLITE" "$TMP" <<'PYEOF'
import os, random, subprocess, sys
comp, shlite, tmp = sys.argv[1], sys.argv[2], sys.argv[3]
rng = random.Random(20261231)
seeds = [
    b"",
    b"\x00\xff\xfe\x7fELF",
    b"function f(",
    b"record A { x: }",
    b"let x = " + b"(" * 200 + b"1" + b")" * 200,
    b"let s = \"unterminated string",
    b"// @roc(caps=unknown_cap)\nprint(1)\n",
]
for i in range(60):
    if i < len(seeds):
        data = seeds[i]
    else:
        n = rng.randint(1, 512)
        data = bytes(rng.getrandbits(8) for _ in range(n))
    p = os.path.join(tmp, f"fuzz_{i}.noqeri")
    with open(p, "wb") as f:
        f.write(data)
    for exe in (comp, shlite):
        res = subprocess.run([exe, "check", p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=3)
        if res.returncode < 0:
            raise SystemExit(f"CRASH: {exe} killed by signal {-res.returncode} on {p}")
print("PASS: 60 malformed/fuzz inputs x 2 compilers = 120 checks, 0 crashes, 0 hangs")
PYEOF

echo "[security_test] ALL PASSED"
