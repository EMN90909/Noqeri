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
if "$COMPILER" check "$TMP_DIR/lse_good_migrate.noqeri" 2>"$TMP_DIR/lse_marker.err"; then echo "FAIL: unauthenticated migration marker accepted" >&2; exit 1; fi
grep -q "NQR-LSE1003" "$TMP_DIR/lse_marker.err"
echo "PASS: LSE marker without executable migration rejected"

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
"$COMPILER" emit-c --overflow "$TMP_DIR/c11_ovf.noqeri" "$TMP_DIR/c11_ovf.c"
cc -std=c11 -O2 "$TMP_DIR/c11_ovf.c" -o "$TMP_DIR/c11_ovf"
if "$TMP_DIR/c11_ovf" >/dev/null 2>&1; then
  echo "FAIL: C11 emit-c binary should have aborted on signed integer overflow" >&2
  exit 1
fi
echo "PASS: C11 emit-c opt-in signed arithmetic overflow trap enforced"
# Default arithmetic is wrapping, independently of the opt-in trap profile.
cat > "$TMP_DIR/c11_wrap.noqeri" <<'EOF'
export function main(): int {
    let x: i64 = 9223372036854775807
    let y: i64 = 1
    print(x + y)
    return 0
}
EOF
"$COMPILER" emit-c "$TMP_DIR/c11_wrap.noqeri" "$TMP_DIR/c11_wrap.c"
cc -std=c11 -O2 -fsanitize=undefined -fno-sanitize-recover=all "$TMP_DIR/c11_wrap.c" -o "$TMP_DIR/c11_wrap"
test "$("$TMP_DIR/c11_wrap")" = "-9223372036854775808"
echo "PASS: C11 emit-c default wrapping without signed-overflow UB"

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

echo "[continuity_test] ALL PASSED"
