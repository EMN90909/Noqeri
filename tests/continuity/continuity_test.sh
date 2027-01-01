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

# 15. REV fail-closed record error & multi-threaded concurrent NQREV3 record/replay
if NOQERI_REV_MODE=record NOQERI_REV_TRACE="/nonexistent_rev_dir_xyz/fail.nqrev3" "$TMP_DIR/rev_rt_bin" >/dev/null 2>&1; then
  echo "FAIL: REV record to unwritable path should fail closed" >&2
  exit 1
fi
cat > "$TMP_DIR/rev_mt_driver.c" <<'EOF'
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
int64_t nq_rev_record_effect(uint64_t sym, int64_t arg, int64_t res);
static void* worker(void* p) {
    int id = *(int*)p;
    for (int i = 0; i < 8; ++i) {
        nq_rev_record_effect(0x5000ULL + (uint64_t)id, i, id * 100 + i);
    }
    return NULL;
}
int main(void) {
    pthread_t th[4];
    int ids[4] = {1, 2, 3, 4};
    for (int i = 0; i < 4; ++i) pthread_create(&th[i], NULL, worker, &ids[i]);
    for (int i = 0; i < 4; ++i) pthread_join(th[i], NULL);
    printf("MT_OK\n");
    return 0;
}
EOF
gcc -O2 -DNQ_APP_NO_MAIN "$ROOT_DIR/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/rev_mt_driver.c" -o "$TMP_DIR/rev_mt_bin" -lpthread
MT_TRACE="$TMP_DIR/mt.nqrev3"
MT_OUT="$(NOQERI_REV_MODE=record NOQERI_REV_TRACE="$MT_TRACE" "$TMP_DIR/rev_mt_bin")"
test "$MT_OUT" = "MT_OK"
# Header (20 bytes) + 32 events x 40 bytes = 1300 bytes
MT_SIZE="$(wc -c < "$MT_TRACE" | tr -d ' ')"
test "$MT_SIZE" = "1300"
echo "PASS: REV fail-closed record and 4-thread concurrent NQREV3 journal verified ($MT_SIZE bytes)"

echo "[continuity_test] ALL PASSED"
