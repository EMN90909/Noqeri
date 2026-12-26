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

if [ -f "$ROOT_DIR/tests/irrig.noqeri" ]; then
  echo "[continuity_test] 7. Running continuity inspect on tests/irrig.noqeri..."
  "$COMPILER" continuity inspect "$ROOT_DIR/tests/irrig.noqeri"
fi

echo "[continuity_test] ALL PASSED"
