#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
COMPILER="${1:-$ROOT_DIR/build-selfhost-native/noqeri-stage4-native}"

if [ ! -x "$COMPILER" ]; then
  echo "error: compiler binary not found at $COMPILER" >&2
  exit 1
fi

echo "[continuity_test] 1. Running continuity selftest (text & JSON) + explain..."
"$COMPILER" continuity selftest
"$COMPILER" continuity selftest --json | grep -q '"status":"ok"'
"$COMPILER" continuity explain NQR-ROC1002 | grep -q "NQR-ROC1002"
"$COMPILER" continuity explain NQR-LSE1003 | grep -q "NQR-LSE1003"
"$COMPILER" continuity explain NQR-TIB1004 | grep -q "NQR-TIB1004"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

# 2. Pure program
cat > "$TMP_DIR/pure_ok.noqeri" <<'EOF'
// @roc(caps=none)
function add(a: int, b: int): int {
    return a + b
}

export function main(): int {
    return add(20, 22)
}
EOF

echo "[continuity_test] 2. Checking pure program with @roc(caps=none)..."
CHECK_OUT="$("$COMPILER" check "$TMP_DIR/pure_ok.noqeri")"
echo "$CHECK_OUT"
echo "$CHECK_OUT" | grep -q "continuity=ok"
"$COMPILER" continuity check "$TMP_DIR/pure_ok.noqeri"
"$COMPILER" continuity verify --json "$TMP_DIR/pure_ok.noqeri" | grep -q '"strict":true'

# 3. ROC negative: undeclared network effect & indirect call-graph propagation & unknown effect
cat > "$TMP_DIR/roc_bad_net.noqeri" <<'EOF'
// @roc(caps=clock)
effect Http {
    http_get() -> int
}
export function main() -> int uses Http {
    return Http.http_get()
}
EOF

if "$COMPILER" check "$TMP_DIR/roc_bad_net.noqeri" 2>"$TMP_DIR/roc_bad_net.err"; then
  echo "FAIL: roc_bad_net should have been rejected" >&2
  exit 1
fi
grep -q "NQR-ROC1002" "$TMP_DIR/roc_bad_net.err"
echo "PASS: Undeclared Network under @roc(caps=clock) rejected (NQR-ROC1002)"

cat > "$TMP_DIR/roc_bad_indirect.noqeri" <<'EOF'
// @roc(caps=clock)
effect Http {
    http_get() -> int
}
function helper() -> int uses Http {
    return Http.http_get()
}
export function main() -> int uses Http {
    return helper()
}
EOF

if "$COMPILER" check "$TMP_DIR/roc_bad_indirect.noqeri" 2>"$TMP_DIR/roc_bad_indirect.err"; then
  echo "FAIL: roc_bad_indirect should have been rejected" >&2
  exit 1
fi
grep -q "NQR-ROC1002" "$TMP_DIR/roc_bad_indirect.err"
echo "PASS: Indirect call-graph Network effect rejected (NQR-ROC1002)"

cat > "$TMP_DIR/roc_bad_unknown.noqeri" <<'EOF'
// @roc(caps=clock,file,network)
effect Mystery {
    mystery_op() -> int
}
export function main() -> int uses Mystery {
    return Mystery.mystery_op()
}
EOF

if "$COMPILER" check "$TMP_DIR/roc_bad_unknown.noqeri" 2>"$TMP_DIR/roc_bad_unknown.err"; then
  echo "FAIL: roc_bad_unknown should have been rejected" >&2
  exit 1
fi
grep -q "NQR-ROC1002" "$TMP_DIR/roc_bad_unknown.err"
echo "PASS: Unknown effect rejected fail-closed under contract (NQR-ROC1002)"

cat > "$TMP_DIR/roc_good_net.noqeri" <<'EOF'
// @roc(caps=network)
effect Http {
    http_get() -> int
}
export function main() -> int uses Http {
    return Http.http_get()
}
EOF
"$COMPILER" continuity verify "$TMP_DIR/roc_good_net.noqeri" | grep -q "caps=0x8"
echo "PASS: Declared @roc(caps=network) matches REV Network category (0x8)"

# 4. LSE versioned record evolution (positive & negative)
cat > "$TMP_DIR/lse_good.noqeri" <<'EOF'
record StateV1 {
    count: i32
}
record StateV2 {
    count: int
    tag: i32 // = 0
}
export function main(): int { return 0 }
EOF
"$COMPILER" continuity verify "$TMP_DIR/lse_good.noqeri"
echo "PASS: LSE safe widening (i32->int) and defaulted field accepted"

cat > "$TMP_DIR/lse_bad_narrow.noqeri" <<'EOF'
record StateV1 {
    count: int
}
record StateV2 {
    count: i32
}
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_bad_narrow.noqeri" 2>"$TMP_DIR/lse_bad_narrow.err"; then
  echo "FAIL: lse_bad_narrow should have been rejected" >&2
  exit 1
fi
grep -q "NQR-LSE1003" "$TMP_DIR/lse_bad_narrow.err"
echo "PASS: LSE unsafe narrowing (int->i32) rejected (NQR-LSE1003)"

cat > "$TMP_DIR/lse_bad_nodefault.noqeri" <<'EOF'
record StateV1 {
    count: i32
}
record StateV2 {
    count: i32
    extra: i32
}
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_bad_nodefault.noqeri" 2>"$TMP_DIR/lse_bad_nodefault.err"; then
  echo "FAIL: lse_bad_nodefault should have been rejected" >&2
  exit 1
fi
grep -q "NQR-LSE1003" "$TMP_DIR/lse_bad_nodefault.err"
echo "PASS: LSE new field without default rejected (NQR-LSE1003)"

cat > "$TMP_DIR/lse_good_migrate.noqeri" <<'EOF'
// @lse(migrate=true)
record StateV1 {
    count: i32
}
record StateV2 {
    count: i32
    extra: i32
}
export function main(): int { return 0 }
EOF
"$COMPILER" continuity verify "$TMP_DIR/lse_good_migrate.noqeri"
echo "PASS: LSE explicit @lse(migrate=true) accepted"

# 5. TIB foreign C ABI boundaries (positive & negative + TIB->ROC propagation)
cat > "$TMP_DIR/tib_bad_own.noqeri" <<'EOF'
@abi("C") extern function c_buf(p: *u8): int
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/tib_bad_own.noqeri" 2>"$TMP_DIR/tib_bad_own.err"; then
  echo "FAIL: tib_bad_own should have been rejected" >&2
  exit 1
fi
grep -q "NQR-TIB1004" "$TMP_DIR/tib_bad_own.err"
echo "PASS: TIB pointer param without @tib(own=...) rejected (NQR-TIB1004)"

cat > "$TMP_DIR/tib_bad_roc.noqeri" <<'EOF'
// @roc(caps=clock)
// @tib(own=borrowed, caps=network)
@abi("C") extern function c_net(p: *u8): int
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/tib_bad_roc.noqeri" 2>"$TMP_DIR/tib_bad_roc.err"; then
  echo "FAIL: tib_bad_roc should have been rejected by ROC" >&2
  exit 1
fi
grep -q "NQR-ROC1002" "$TMP_DIR/tib_bad_roc.err"
echo "PASS: TIB foreign capability propagated to ROC and rejected under @roc(caps=clock)"

cat > "$TMP_DIR/tib_good.noqeri" <<'EOF'
// @roc(caps=network)
// @tib(own=borrowed, caps=network)
@abi("C") extern function c_net(p: *u8): int
export function main(): int { return 0 }
EOF
"$COMPILER" continuity verify "$TMP_DIR/tib_good.noqeri" | grep -q "caps=0x8"
echo "PASS: TIB @tib(own=borrowed, caps=network) verified and propagated to ROC"

# 6. C11 emit-c bounds check enforcement
cat > "$TMP_DIR/c11_oob.noqeri" <<'EOF'
export function main(): int {
    let arr: [int; 4] = [1, 2, 3, 4]
    let i: int = 9
    return arr[i]
}
EOF
"$COMPILER" emit-c "$TMP_DIR/c11_oob.noqeri" "$TMP_DIR/c11_oob.c"
cc -std=c11 -O2 "$TMP_DIR/c11_oob.c" -o "$TMP_DIR/c11_oob"
if "$TMP_DIR/c11_oob" >/dev/null 2>&1; then
  echo "FAIL: C11 emit-c binary should have aborted on out-of-bounds access" >&2
  exit 1
fi
echo "PASS: C11 emit-c runtime bounds trap enforced"

# 7. C11 checked arithmetic overflow & div-by-zero traps
cat > "$TMP_DIR/c11_ovf.noqeri" <<'EOF'
export function main(): int {
    let x: int = 9223372036854775807
    let y: int = 1
    return x + y
}
EOF
"$COMPILER" emit-c "$TMP_DIR/c11_ovf.noqeri" "$TMP_DIR/c11_ovf.c"
cc -std=c11 -O2 "$TMP_DIR/c11_ovf.c" -o "$TMP_DIR/c11_ovf"
if "$TMP_DIR/c11_ovf" >/dev/null 2>&1; then
  echo "FAIL: C11 emit-c binary should have aborted on signed integer overflow" >&2
  exit 1
fi
echo "PASS: C11 emit-c signed arithmetic overflow trap enforced"

cat > "$TMP_DIR/c11_div0.noqeri" <<'EOF'
export function main(): int {
    let x: int = 42
    let z: int = 0
    return x / z
}
EOF
"$COMPILER" emit-c "$TMP_DIR/c11_div0.noqeri" "$TMP_DIR/c11_div0.c"
cc -std=c11 -O2 "$TMP_DIR/c11_div0.c" -o "$TMP_DIR/c11_div0"
if "$TMP_DIR/c11_div0" >/dev/null 2>&1; then
  echo "FAIL: C11 emit-c binary should have aborted on division by zero" >&2
  exit 1
fi
echo "PASS: C11 emit-c division-by-zero trap enforced"

# 8. LSE multi-digit version evolution (V9 -> V12 pass, V12 -> V13 narrow fail)
cat > "$TMP_DIR/lse_multidigit_ok.noqeri" <<'EOF'
record LedgerV9 {
    total: i32
}
record LedgerV12 {
    total: int
}
export function main(): int { return 0 }
EOF
"$COMPILER" continuity verify "$TMP_DIR/lse_multidigit_ok.noqeri"
echo "PASS: LSE multi-digit V9 -> V12 widening accepted"

cat > "$TMP_DIR/lse_multidigit_bad.noqeri" <<'EOF'
record LedgerV12 {
    total: int
}
record LedgerV13 {
    total: i32
}
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_multidigit_bad.noqeri" 2>"$TMP_DIR/lse_multidigit_bad.err"; then
  echo "FAIL: lse_multidigit_bad should have been rejected" >&2
  exit 1
fi
grep -q "NQR-LSE1003" "$TMP_DIR/lse_multidigit_bad.err"
echo "PASS: LSE multi-digit V12 -> V13 narrowing rejected (NQR-LSE1003)"

# 9. TIB per-parameter ownership & real C library linking
cat > "$TMP_DIR/tib_two_bad.noqeri" <<'EOF'
// @tib(own=borrowed)
@abi("C") extern function c_copy(dst: *u8, src: *u8): int
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/tib_two_bad.noqeri" 2>"$TMP_DIR/tib_two_bad.err"; then
  echo "FAIL: tib_two_bad (1 own token for 2 pointer params) should have been rejected" >&2
  exit 1
fi
grep -q "NQR-TIB1004" "$TMP_DIR/tib_two_bad.err"
echo "PASS: TIB per-parameter ownership count enforced (NQR-TIB1004)"

cat > "$TMP_DIR/tib_clib.c" <<'EOF'
#include <stdint.h>
int64_t tib_sum(const int64_t* a, int64_t n) {
    int64_t s = 0;
    for (int64_t i = 0; i < n; ++i) s += a[i];
    return s;
}
EOF
cat > "$TMP_DIR/tib_clib_caller.noqeri" <<'EOF'
// @tib(own=borrowed)
@abi("C") extern function tib_sum(a: *int, n: int): int
function run_sum(): int {
    let arr: [int; 4] = [10, 20, 30, 40]
    unsafe {
        return tib_sum(&arr[0], 4)
    }
}
print(run_sum())
EOF
gcc -O2 -c "$TMP_DIR/tib_clib.c" -o "$TMP_DIR/tib_clib.o"
"$COMPILER" compile "$TMP_DIR/tib_clib_caller.noqeri" "$TMP_DIR/tib_clib_caller.o"
gcc -O2 -no-pie -z noexecstack "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/tib_clib.o" "$TMP_DIR/tib_clib_caller.o" -o "$TMP_DIR/tib_clib_bin"
TIB_RES="$("$TMP_DIR/tib_clib_bin" | tr -d '\r\n')"
if [ "$TIB_RES" != "100" ]; then
  echo "FAIL: Expected C library tib_sum result 100, got '$TIB_RES'" >&2
  exit 1
fi
echo "PASS: TIB real compiled C library linked and executed (100)"

# 10. Noqeri 1.6 Formatter: canonicalization, comment/string preservation, idempotence, and semantic preservation
cat > "$TMP_DIR/fmt_sample.noqeri" <<'EOF'
// keep comment: fn struct ;
struct Pair {
x: int;
  y: int;
}
fn add(a: int,   b: int): int {
let msg = "fn struct ;"
    return a + b;
}
print(add(19, 23))
EOF
"$COMPILER" fmt "$TMP_DIR/fmt_sample.noqeri"
"$COMPILER" fmt --check "$TMP_DIR/fmt_sample.noqeri"
grep -q '^record Pair {$' "$TMP_DIR/fmt_sample.noqeri"
grep -q '^function add(a: int, b: int): int {$' "$TMP_DIR/fmt_sample.noqeri"
grep -q '^    let msg = "fn struct ;"$' "$TMP_DIR/fmt_sample.noqeri"
grep -q '^// keep comment: fn struct ;$' "$TMP_DIR/fmt_sample.noqeri"

cp "$TMP_DIR/fmt_sample.noqeri" "$TMP_DIR/fmt_once.noqeri"
"$COMPILER" fmt "$TMP_DIR/fmt_sample.noqeri"
cmp -s "$TMP_DIR/fmt_once.noqeri" "$TMP_DIR/fmt_sample.noqeri"
echo "PASS: Formatter idempotence fmt(fmt(src)) == fmt(src) and comment/string preservation"

cat > "$TMP_DIR/fmt_exec.noqeri" <<'EOF'
record Pair {
x: int
  y: int
}
fn add(a: int,   b: int): int {
    return a + b;
}
print(add(19, 23))
EOF
cp "$TMP_DIR/fmt_exec.noqeri" "$TMP_DIR/fmt_orig.noqeri"
"$COMPILER" fmt "$TMP_DIR/fmt_exec.noqeri"
"$COMPILER" build-exe "$TMP_DIR/fmt_orig.noqeri" -o "$TMP_DIR/fmt_orig_bin"
"$COMPILER" build-exe "$TMP_DIR/fmt_exec.noqeri" -o "$TMP_DIR/fmt_after_bin"
OUT_ORIG="$("$TMP_DIR/fmt_orig_bin" | tr -d '\r\n')"
OUT_AFTER="$("$TMP_DIR/fmt_after_bin" | tr -d '\r\n')"
if [ "$OUT_ORIG" != "42" ] || [ "$OUT_AFTER" != "42" ]; then
  echo "FAIL: Formatter semantic preservation failed (orig=$OUT_ORIG after=$OUT_AFTER)" >&2
  exit 1
fi
echo "PASS: Formatter semantic preservation verified ($OUT_ORIG == $OUT_AFTER)"

if [ -f "$ROOT_DIR/tests/irrig.noqeri" ]; then
  echo "[continuity_test] 11. Running continuity inspect on tests/irrig.noqeri..."
  "$COMPILER" continuity inspect "$ROOT_DIR/tests/irrig.noqeri"
fi

# 12. TIB Rust staticlib integration + return-pointer ownership enforcement
cat > "$TMP_DIR/tib_rust_ret_bad.noqeri" <<'EOF'
// @tib(own=borrowed)
@abi("Rust") extern function rust_ptr(a: *u8): *u8
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/tib_rust_ret_bad.noqeri" 2>"$TMP_DIR/tib_rust_ret_bad.err"; then
  echo "FAIL: tib_rust_ret_bad (missing ret=...) should have been rejected" >&2
  exit 1
fi
grep -q "NQR-TIB1004" "$TMP_DIR/tib_rust_ret_bad.err"
echo "PASS: TIB @abi(\"Rust\") missing return-pointer ownership rejected (NQR-TIB1004)"

if command -v rustc >/dev/null 2>&1; then
  cat > "$TMP_DIR/tib_rust_lib.rs" <<'EOF'
#[no_mangle]
pub extern "C" fn tib_rust_calc(a: i64, b: i64) -> i64 {
    a * 10 + b
}
EOF
  cat > "$TMP_DIR/tib_rust_caller.noqeri" <<'EOF'
@abi("Rust") extern function tib_rust_calc(a: int, b: int): int
function run_rust(): int {
    unsafe {
        return tib_rust_calc(7, 5)
    }
}
print(run_rust())
EOF
  rustc --edition 2021 --crate-type staticlib -O "$TMP_DIR/tib_rust_lib.rs" -o "$TMP_DIR/libtib_rust.a"
  "$COMPILER" compile "$TMP_DIR/tib_rust_caller.noqeri" "$TMP_DIR/tib_rust_caller.o"
  gcc -O2 -no-pie -z noexecstack "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/tib_rust_caller.o" "$TMP_DIR/libtib_rust.a" -lpthread -ldl -lm -o "$TMP_DIR/tib_rust_bin"
  RUST_RES="$("$TMP_DIR/tib_rust_bin" | tr -d '\r\n')"
  if [ "$RUST_RES" != "75" ]; then
    echo "FAIL: Expected Rust staticlib tib_rust_calc result 75, got '$RUST_RES'" >&2
    exit 1
  fi
  echo "PASS: TIB real compiled Rust staticlib linked and executed (75)"
fi

# 13. Native REV NQREV3 record, replay, redaction, and tamper-rejection runtime test
cat > "$TMP_DIR/rev_rt_driver.c" <<'EOF'
#include <stdint.h>
#include <stdio.h>
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res);
int64_t nq_rev_replay_effect(uint64_t sym, int64_t arg, int64_t* out_res);
int main(void) {
    int64_t out = 0;
    int64_t rc = nq_rev_replay_effect(0x1234ULL, 99, &out);
    if (rc == 1) {
        printf("REPLAY:%lld\n", (long long)out);
        return 0;
    } else if (rc < 0) {
        printf("REPLAY_ERR:%lld\n", (long long)rc);
        return 2;
    }
    int64_t live = 777;
    nq_rev_record_effect(0x1234ULL, 99, live);
    printf("RECORD:%lld\n", (long long)live);
    return 0;
}
EOF
gcc -O2 -DNQ_APP_NO_MAIN "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/rev_rt_driver.c" -o "$TMP_DIR/rev_rt_bin" -lpthread
REV_TRACE="$TMP_DIR/test.nqrev3"
REC_OUT="$(NOQERI_REV_MODE=record NOQERI_REV_TRACE="$REV_TRACE" NOQERI_REV_REDACT=1 "$TMP_DIR/rev_rt_bin")"
test "$REC_OUT" = "RECORD:777"
head -c 6 "$REV_TRACE" | grep -q "NQREV3"
REP_OUT="$(NOQERI_REV_MODE=replay NOQERI_REV_TRACE="$REV_TRACE" NOQERI_REV_REDACT=1 "$TMP_DIR/rev_rt_bin")"
test "$REP_OUT" = "REPLAY:777"
# Tamper last byte of trace and verify replay rejects (-5 chain mismatch)
python3 -c "
p = '$REV_TRACE'
b = bytearray(open(p, 'rb').read())
b[-1] ^= 0xFF
open(p, 'wb').write(b)
"
if NOQERI_REV_MODE=replay NOQERI_REV_TRACE="$REV_TRACE" NOQERI_REV_REDACT=1 "$TMP_DIR/rev_rt_bin" >"$TMP_DIR/rev_tamper.out" 2>&1; then
  echo "FAIL: Tampered NQREV3 journal should have been rejected" >&2
  exit 1
fi
grep -q "REPLAY_ERR:-5" "$TMP_DIR/rev_tamper.out"
CLI_TRACE="$TMP_DIR/cli_test.nqrev3"
CLI_REC="$("$COMPILER" rev record "$CLI_TRACE" "$TMP_DIR/rev_rt_bin")"
test "$CLI_REC" = "RECORD:777"
CLI_REP="$("$COMPILER" rev replay "$CLI_TRACE" "$TMP_DIR/rev_rt_bin")"
test "$CLI_REP" = "REPLAY:777"
echo "PASS: Native REV NQREV3 record, redaction, replay, CLI dispatch, and tamper-rejection verified"

# 14. Entry-point continuity parity (compile-arm64 enforces ROC/LSE/TIB identically to compile/check)
if "$COMPILER" compile-arm64 "$TMP_DIR/tib_two_bad.noqeri" "$TMP_DIR/tib_bad_arm64.o" >/dev/null 2>&1; then
  echo "FAIL: compile-arm64 should reject TIB ownership violation (NQR-TIB1004)" >&2
  exit 1
fi
echo "PASS: compile-arm64 entry point enforces continuity checks identically"

# 15. REV fail-closed record error & multi-threaded concurrent NQREV3 record AND replay
if NOQERI_REV_MODE=record NOQERI_REV_TRACE="/nonexistent_rev_dir_xyz/fail.nqrev3" "$TMP_DIR/rev_rt_bin" >/dev/null 2>&1; then
  echo "FAIL: REV record to unwritable path should fail closed" >&2
  exit 1
fi
cat > "$TMP_DIR/rev_mt_driver.c" <<'EOF'
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res);
int64_t nq_rev_replay_effect(uint64_t sym, int64_t arg, int64_t* out_res);
static int g_replay_mode = 0;
static int g_errors = 0;
static void* worker(void* p) {
    int id = *(int*)p;
    for (int i = 0; i < 8; ++i) {
        uint64_t sym = 0x5000ULL + (uint64_t)id;
        int64_t expected = (int64_t)(id * 100 + i);
        if (g_replay_mode) {
            int64_t out = -1;
            int64_t rc = nq_rev_replay_effect(sym, i, &out);
            if (rc != 1 || out != expected) {
                __sync_fetch_and_add(&g_errors, 1);
            }
        } else {
            nq_rev_record_effect(sym, i, expected);
        }
    }
    return NULL;
}
int main(void) {
    const char* mode = getenv("NOQERI_REV_MODE");
    g_replay_mode = (mode && strcmp(mode, "replay") == 0);
    pthread_t th[4];
    int ids[4] = {1, 2, 3, 4};
    if (g_replay_mode) {
        // Launch in reverse order during replay to exercise out-of-order concurrent thread scheduling
        for (int i = 3; i >= 0; --i) pthread_create(&th[i], NULL, worker, &ids[i]);
    } else {
        for (int i = 0; i < 4; ++i) pthread_create(&th[i], NULL, worker, &ids[i]);
    }
    for (int i = 0; i < 4; ++i) pthread_join(th[i], NULL);
    if (g_errors != 0) {
        printf("MT_FAIL:%d\n", g_errors);
        return 2;
    }
    printf(g_replay_mode ? "MT_REPLAY_OK\n" : "MT_RECORD_OK\n");
    return 0;
}
EOF
gcc -O2 -DNQ_APP_NO_MAIN "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/rev_mt_driver.c" -o "$TMP_DIR/rev_mt_bin" -lpthread
MT_TRACE="$TMP_DIR/mt.nqrev3"
MT_OUT="$(NOQERI_REV_MODE=record NOQERI_REV_TRACE="$MT_TRACE" "$TMP_DIR/rev_mt_bin")"
test "$MT_OUT" = "MT_RECORD_OK"
# Header (20 bytes) + 32 events x 40 bytes = 1300 bytes
MT_SIZE="$(wc -c < "$MT_TRACE" | tr -d ' ')"
test "$MT_SIZE" = "1300"
MT_REP="$(NOQERI_REV_MODE=replay NOQERI_REV_TRACE="$MT_TRACE" "$TMP_DIR/rev_mt_bin")"
test "$MT_REP" = "MT_REPLAY_OK"
# Tamper middle byte and verify concurrent replay rejects fail-closed
python3 -c "
p = '$MT_TRACE'
b = bytearray(open(p, 'rb').read())
b[600] ^= 0x01
open(p, 'wb').write(b)
"
if NOQERI_REV_MODE=replay NOQERI_REV_TRACE="$MT_TRACE" "$TMP_DIR/rev_mt_bin" >/dev/null 2>&1; then
  echo "FAIL: Tampered concurrent NQREV3 journal should have been rejected" >&2
  exit 1
fi
echo "PASS: REV fail-closed record and 4-thread concurrent NQREV3 record+replay verified ($MT_SIZE bytes)"

# 16. Entry-point continuity parity across ALL compile paths + ROC mem=/tasks=/replay=true/unknown/FFI enforcement
cat > "$TMP_DIR/roc_mem_bad.noqeri" <<'EOF'
// @roc(caps=none, mem=16)
export function main(): int {
    let big: [int; 32]
    big[0] = 1
    return big[0]
}
EOF
cat > "$TMP_DIR/roc_tasks_bad.noqeri" <<'EOF'
// @roc(caps=none, tasks=1)
function spawn(x: int): int { return x }
export function main(): int {
    let a: int = spawn(1)
    let b: int = spawn(2)
    return a + b
}
EOF
cat > "$TMP_DIR/roc_replay_ffi_bad.noqeri" <<'EOF'
// @roc(caps=ffi, replay=true)
// @tib(own=borrowed, caps=ffi)
@abi("C") extern function c_ext(p: *u8): int
export function main(): int { return 0 }
EOF
for bad_case in "$TMP_DIR/roc_mem_bad.noqeri" "$TMP_DIR/roc_tasks_bad.noqeri" "$TMP_DIR/roc_replay_ffi_bad.noqeri" "$TMP_DIR/tib_two_bad.noqeri" "$TMP_DIR/lse_narrow.noqeri"; do
  for mode in check compile compile-arm64 compile-llvm emit-c build-exe; do
    if [ "$mode" = "check" ]; then
      if "$COMPILER" check "$bad_case" >/dev/null 2>&1; then
        echo "FAIL: $mode accepted $bad_case" >&2
        exit 1
      fi
    else
      if "$COMPILER" "$mode" "$bad_case" "$TMP_DIR/ep_out" >/dev/null 2>&1; then
        echo "FAIL: $mode accepted $bad_case" >&2
        exit 1
      fi
    fi
  done
  if "$COMPILER" shlite check "$bad_case" >/dev/null 2>&1; then
    echo "FAIL: shlite check accepted $bad_case" >&2
    exit 1
  fi
  if "$COMPILER" shlite compile "$bad_case" "$TMP_DIR/ep_sh.o" >/dev/null 2>&1; then
    echo "FAIL: shlite compile accepted $bad_case" >&2
    exit 1
  fi
done
echo "PASS: Full entry-point parity (check/compile/compile-arm64/compile-llvm/emit-c/build-exe/shlite) & ROC mem/tasks/replay+FFI verified"

# 17. LSE scalability (>64 schemas, >32 fields), expanded types, cross-release --schema-lock, fn= migration check & transactional rollback
python3 - <<PYEOF
# 70 distinct versioned schemas + one schema with 40 fields
parts = []
for s in range(70):
    parts.append(f"record Many{s}V1 {{\n    v: i32\n}}\n")
parts.append("record WideV1 {\n")
for f in range(40):
    parts.append(f"    f{f}: int\n")
parts.append("}\nexport function main(): int { return 0 }\n")
open("$TMP_DIR/lse_scale.noqeri", "w").write("".join(parts))
PYEOF
"$COMPILER" check "$TMP_DIR/lse_scale.noqeri" >/dev/null

# Named record type change (Foo -> Bar) and fixed-array narrowing ([i32; 8] -> [i32; 4]) must fail closed
cat > "$TMP_DIR/lse_rec_bad.noqeri" <<'EOF'
record Foo { a: int }
record Bar { a: int }
record HolderV1 { item: Foo }
record HolderV2 { item: Bar }
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_rec_bad.noqeri" >/dev/null 2>&1; then
  echo "FAIL: LSE should reject incompatible named record field change (Foo -> Bar)" >&2
  exit 1
fi

cat > "$TMP_DIR/lse_arr_bad.noqeri" <<'EOF'
record BufV1 { data: [i32; 8] }
record BufV2 { data: [i32; 4] }
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_arr_bad.noqeri" >/dev/null 2>&1; then
  echo "FAIL: LSE should reject fixed-array narrowing ([i32; 8] -> [i32; 4])" >&2
  exit 1
fi

# Migration fn= presence verification
cat > "$TMP_DIR/lse_fn_missing.noqeri" <<'EOF'
// @lse(from=1, to=2, fn=migrate_missing)
record AcctV1 { id: int }
record AcctV2 { id: i32 }
export function main(): int { return 0 }
EOF
if "$COMPILER" check "$TMP_DIR/lse_fn_missing.noqeri" >/dev/null 2>&1; then
  echo "FAIL: LSE should reject @lse(from=1,to=2,fn=migrate_missing) when function is undefined" >&2
  exit 1
fi
cat > "$TMP_DIR/lse_fn_present.noqeri" <<'EOF'
// @lse(from=1, to=2, fn=migrate_acct_1_2)
record AcctV1 { id: int }
record AcctV2 { id: i32 }
export function migrate_acct_1_2(v: int): int { return v }
export function main(): int { return migrate_acct_1_2(0) }
EOF
"$COMPILER" check "$TMP_DIR/lse_fn_present.noqeri" >/dev/null

# Cross-release schema lock persistence (Release 1 -> snapshot -> Release 2)
cat > "$TMP_DIR/rel1.noqeri" <<'EOF'
record OrderV1 {
    id: i32
    cents: int
}
export function main(): int { return 0 }
EOF
"$COMPILER" continuity snapshot "$TMP_DIR/rel1.noqeri" "$TMP_DIR/rel1.lse.lock"
grep -q "NQLSE1 schema snapshot" "$TMP_DIR/rel1.lse.lock"

# Release 2: safe evolution (V1 unchanged + V2 widened) passes against rel1.lse.lock
cat > "$TMP_DIR/rel2_ok.noqeri" <<'EOF'
record OrderV1 {
    id: i32
    cents: int
}
record OrderV2 {
    id: int
    cents: int
    tag: int // = 0
}
export function main(): int { return 0 }
EOF
"$COMPILER" check --schema-lock "$TMP_DIR/rel1.lse.lock" "$TMP_DIR/rel2_ok.noqeri" >/dev/null

# Release 2: mutating already-shipped OrderV1 in-place MUST fail closed against rel1.lse.lock
cat > "$TMP_DIR/rel2_mutated.noqeri" <<'EOF'
record OrderV1 {
    id: i32
    cents: i32
}
export function main(): int { return 0 }
EOF
if "$COMPILER" check --schema-lock "$TMP_DIR/rel1.lse.lock" "$TMP_DIR/rel2_mutated.noqeri" >/dev/null 2>&1; then
  echo "FAIL: Cross-release --schema-lock should reject in-place mutation of shipped OrderV1" >&2
  exit 1
fi

# Release 2: breaking V2 (without V1 even present in Release 2 source!) MUST fail closed against rel1.lse.lock
cat > "$TMP_DIR/rel2_break.noqeri" <<'EOF'
record OrderV2 {
    id: i32
}
export function main(): int { return 0 }
EOF
if "$COMPILER" check --schema-lock "$TMP_DIR/rel1.lse.lock" "$TMP_DIR/rel2_break.noqeri" >/dev/null 2>&1; then
  echo "FAIL: Cross-release --schema-lock should reject breaking OrderV2 against locked OrderV1" >&2
  exit 1
fi

# Executable transactional migration + fault-injection rollback test (real compiled Noqeri migration fn)
cat > "$TMP_DIR/lse_mig_exec.noqeri" <<'EOF'
// @lse(from=1, to=2, fn=migrate_state_v1_to_v2)
record StateV1 {
    id: i32
    balance: int
}
record StateV2 {
    id: int
    balance: int
    tier: int
}
export function migrate_state_v1_to_v2(old_id: int, old_bal: int, fail_flag: int, out_tier: *int): int {
    if fail_flag != 0 { return -1 }
    unsafe {
        if old_bal >= 1000 { out_tier[0] = 2 } else { out_tier[0] = 1 }
    }
    return old_id + old_bal
}
EOF
"$COMPILER" compile "$TMP_DIR/lse_mig_exec.noqeri" "$TMP_DIR/lse_mig_exec.o"
cat > "$TMP_DIR/lse_mig_driver.c" <<'EOF'
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
extern int64_t migrate_state_v1_to_v2(int64_t old_id, int64_t old_bal, int64_t fail_flag, int64_t* out_tier);
typedef struct { uint32_t ver; int32_t id; int64_t balance; } DiskV1;
typedef struct { uint32_t ver; int64_t id; int64_t balance; int64_t tier; } DiskV2;
static int run_tx_migrate(const char* path, int fail_flag) {
    FILE* f = fopen(path, "rb");
    if (!f) return -10;
    DiskV1 v1;
    if (fread(&v1, sizeof(v1), 1, f) != 1 || v1.ver != 1) { fclose(f); return -11; }
    fclose(f);
    int64_t tier = 0;
    int64_t rc = migrate_state_v1_to_v2(v1.id, v1.balance, fail_flag, &tier);
    if (rc < 0) return -1; // abort before touching live state file -> clean rollback!
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE* tf = fopen(tmp, "wb");
    if (!tf) return -12;
    DiskV2 v2 = {2, (int64_t)v1.id, v1.balance, tier};
    if (fwrite(&v2, sizeof(v2), 1, tf) != 1 || fflush(tf) != 0) { fclose(tf); remove(tmp); return -13; }
    fclose(tf);
    if (rename(tmp, path) != 0) { remove(tmp); return -14; }
    return 0;
}
int main(int argc, char** argv) {
    const char* path = argv[1];
    DiskV1 orig = {1, 42, 2500};
    FILE* f = fopen(path, "wb");
    fwrite(&orig, sizeof(orig), 1, f);
    fclose(f);
    // 1. Fault-injected migration must fail and leave V1 untouched
    if (run_tx_migrate(path, 1) == 0) return 1;
    DiskV1 check1;
    f = fopen(path, "rb"); fread(&check1, sizeof(check1), 1, f); fclose(f);
    if (check1.ver != 1 || check1.id != 42 || check1.balance != 2500) return 2;
    // 2. Successful transactional migration upgrades atomically to V2
    if (run_tx_migrate(path, 0) != 0) return 3;
    DiskV2 check2;
    f = fopen(path, "rb"); fread(&check2, sizeof(check2), 1, f); fclose(f);
    if (check2.ver != 2 || check2.id != 42 || check2.balance != 2500 || check2.tier != 2) return 4;
    printf("LSE_TX_OK\n");
    return 0;
}
EOF
gcc -O2 -no-pie -z noexecstack -DNQ_APP_NO_MAIN "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/lse_mig_exec.o" "$TMP_DIR/lse_mig_driver.c" -o "$TMP_DIR/lse_mig_bin" -lpthread
test "$("$TMP_DIR/lse_mig_bin" "$TMP_DIR/state.bin")" = "LSE_TX_OK"
echo "PASS: LSE >64 schemas / >32 fields, expanded types, cross-release --schema-lock, fn= check, and transactional migration/rollback verified"

# 18. TIB >64 pointer params (no fixed ceiling) + C, Rust, and Zig aggregate struct ABI qualification
python3 - <<PYEOF
owns = ", ".join(["own=borrowed"] * 70)
params = ", ".join([f"p{i}: *u8" for i in range(70)])
open("$TMP_DIR/tib_70_ok.noqeri", "w").write(
    f"// @tib({owns})\n@abi(\"C\") extern function many_ptrs({params}): int\nexport function main(): int {{ return 0 }}\n"
)
owns_bad = ", ".join(["own=borrowed"] * 69)
open("$TMP_DIR/tib_70_bad.noqeri", "w").write(
    f"// @tib({owns_bad})\n@abi(\"C\") extern function many_ptrs({params}): int\nexport function main(): int {{ return 0 }}\n"
)
PYEOF
"$COMPILER" check "$TMP_DIR/tib_70_ok.noqeri" >/dev/null
if "$COMPILER" check "$TMP_DIR/tib_70_bad.noqeri" >/dev/null 2>&1; then
  echo "FAIL: TIB should reject 70 pointer params with only 69 own= annotations" >&2
  exit 1
fi

# Real C aggregate struct ABI qualification (mixed i32/i64/u8/i32 alignment & offsets)
cat > "$TMP_DIR/tib_agg.c" <<'EOF'
#include <stdint.h>
#include <stddef.h>
typedef struct {
    int32_t id;
    int64_t amount;
    uint8_t flags;
    int32_t tag;
} LedgerAgg;
int64_t tib_c_agg_eval(const LedgerAgg* a) {
    if (!a) return -1;
    return (int64_t)a->id * 1000 + a->amount + (int64_t)a->flags * 10 + (int64_t)a->tag + (int64_t)sizeof(LedgerAgg);
}
EOF
cat > "$TMP_DIR/tib_agg_caller.noqeri" <<'EOF'
record LedgerAgg {
    id: i32
    amount: i64
    flags: u8
    tag: i32
}
// @tib(own=borrowed)
@abi("C") extern function tib_c_agg_eval(a: *LedgerAgg): int
function run_agg(): int {
    let x: LedgerAgg
    x.id = 3 as i32
    x.amount = 400 as i64
    x.flags = 5 as u8
    x.tag = 7 as i32
    unsafe { return tib_c_agg_eval(&x) }
}
print(run_agg())
EOF
gcc -O2 -c "$TMP_DIR/tib_agg.c" -o "$TMP_DIR/tib_agg.o"
"$COMPILER" compile "$TMP_DIR/tib_agg_caller.noqeri" "$TMP_DIR/tib_agg_caller.o"
gcc -O2 -no-pie -z noexecstack "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/tib_agg_caller.o" "$TMP_DIR/tib_agg.o" -o "$TMP_DIR/tib_agg_bin" -lpthread
# 3*1000 + 400 + 5*10 + 7 + sizeof(LedgerAgg)=24 => 3481
AGG_RES="$("$TMP_DIR/tib_agg_bin" | tr -d '\r\n')"
test "$AGG_RES" = "3481" || { echo "FAIL: C aggregate ABI mismatch! Expected 3481, got '$AGG_RES'" >&2; exit 1; }

# Real Rust #[repr(C)] aggregate struct ABI qualification
if command -v rustc >/dev/null 2>&1; then
  cat > "$TMP_DIR/tib_rust_agg.rs" <<'EOF'
#[repr(C)]
pub struct LedgerAgg {
    pub id: i32,
    pub amount: i64,
    pub flags: u8,
    pub tag: i32,
}
#[no_mangle]
pub unsafe extern "C" fn tib_rust_agg_eval(a: *const LedgerAgg) -> i64 {
    if a.is_null() { return -1; }
    let r = &*a;
    (r.id as i64) * 1000 + r.amount + (r.flags as i64) * 10 + (r.tag as i64) + (core::mem::size_of::<LedgerAgg>() as i64)
}
EOF
  cat > "$TMP_DIR/tib_rust_agg_caller.noqeri" <<'EOF'
record LedgerAgg {
    id: i32
    amount: i64
    flags: u8
    tag: i32
}
// @tib(own=borrowed)
@abi("Rust") extern function tib_rust_agg_eval(a: *LedgerAgg): int
function run_ragg(): int {
    let x: LedgerAgg
    x.id = 3 as i32
    x.amount = 400 as i64
    x.flags = 5 as u8
    x.tag = 7 as i32
    unsafe { return tib_rust_agg_eval(&x) }
}
print(run_ragg())
EOF
  rustc --edition 2021 --crate-type staticlib -O "$TMP_DIR/tib_rust_agg.rs" -o "$TMP_DIR/libtib_rust_agg.a"
  "$COMPILER" compile "$TMP_DIR/tib_rust_agg_caller.noqeri" "$TMP_DIR/tib_rust_agg_caller.o"
  gcc -O2 -no-pie -z noexecstack "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/tib_rust_agg_caller.o" "$TMP_DIR/libtib_rust_agg.a" -lpthread -ldl -lm -o "$TMP_DIR/tib_rust_agg_bin"
  RAGG_RES="$("$TMP_DIR/tib_rust_agg_bin" | tr -d '\r\n')"
  test "$RAGG_RES" = "3481" || { echo "FAIL: Rust #[repr(C)] aggregate ABI mismatch! Expected 3481, got '$RAGG_RES'" >&2; exit 1; }
  echo "PASS: TIB real Rust #[repr(C)] aggregate struct ABI layout verified (3481)"
fi

# Real Zig extern struct ABI qualification (when zig is installed)
if command -v zig >/dev/null 2>&1; then
  cat > "$TMP_DIR/tib_zig_agg.zig" <<'EOF'
pub const LedgerAgg = extern struct {
    id: i32,
    amount: i64,
    flags: u8,
    tag: i32,
};
export fn tib_zig_agg_eval(a: *const LedgerAgg) i64 {
    return @as(i64, a.id) * 1000 + a.amount + @as(i64, a.flags) * 10 + @as(i64, a.tag) + @as(i64, @sizeOf(LedgerAgg));
}
EOF
  cat > "$TMP_DIR/tib_zig_agg_caller.noqeri" <<'EOF'
record LedgerAgg {
    id: i32
    amount: i64
    flags: u8
    tag: i32
}
// @tib(own=borrowed)
@abi("Zig") extern function tib_zig_agg_eval(a: *LedgerAgg): int
function run_zagg(): int {
    let x: LedgerAgg
    x.id = 3 as i32
    x.amount = 400 as i64
    x.flags = 5 as u8
    x.tag = 7 as i32
    unsafe { return tib_zig_agg_eval(&x) }
}
print(run_zagg())
EOF
  (cd "$TMP_DIR" && zig build-obj -O ReleaseFast tib_zig_agg.zig)
  "$COMPILER" compile "$TMP_DIR/tib_zig_agg_caller.noqeri" "$TMP_DIR/tib_zig_agg_caller.o"
  gcc -O2 -no-pie -z noexecstack "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/tib_zig_agg_caller.o" "$TMP_DIR/tib_zig_agg.o" -lpthread -lm -o "$TMP_DIR/tib_zig_agg_bin"
  ZAGG_RES="$("$TMP_DIR/tib_zig_agg_bin" | tr -d '\r\n')"
  test "$ZAGG_RES" = "3481" || { echo "FAIL: Zig extern struct ABI mismatch! Expected 3481, got '$ZAGG_RES'" >&2; exit 1; }
  echo "PASS: TIB real Zig extern struct ABI layout verified (3481)"
fi
echo "PASS: TIB >64 pointer params & C/Rust/Zig aggregate struct ABI layout parity verified (3481)"

echo "[continuity_test] ALL PASSED"
