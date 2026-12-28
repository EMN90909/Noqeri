#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SELFHOST="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
SHLITE="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

if [ ! -x "$SELFHOST" ] || [ ! -x "$SHLITE" ]; then
  echo "missing selfhost binaries; run scripts/bootstrap-native.sh" >&2
  exit 1
fi

SRC="$TMP_DIR/target_prog.noqeri"
cat > "$SRC" <<'EOF'
function main(): int {
    let a: int = 21
    return a * 2
}
EOF

# Verify target list parity between Selfhost NIR and SHLite
"$SELFHOST" targets > "$TMP_DIR/sh_targets.txt"
"$SHLITE" targets > "$TMP_DIR/lite_targets.txt"
diff -u "$TMP_DIR/sh_targets.txt" "$TMP_DIR/lite_targets.txt"
test "$(wc -l < "$TMP_DIR/sh_targets.txt")" -eq 24

# Verify pure-Noqeri runtime module checks under both Selfhost NIR and SHLite
"$SELFHOST" check "$ROOT/Runtime/noqeri/target_rt.noqeri"
"$SHLITE" check "$ROOT/Runtime/noqeri/target_rt.noqeri"

OSES=(linux windows openbsd macos freebsd android)
BITS=(64 32 16 8)

count=0
for os in "${OSES[@]}"; do
  for bits in "${BITS[@]}"; do
    spec="${os}-${bits}"
    ll="$TMP_DIR/${spec}.ll"
    cfile="$TMP_DIR/${spec}.c"
    obj="$TMP_DIR/${spec}.o"

    # SH LLVM
    "$SELFHOST" compile-llvm "--target=${spec}" "$SRC" -o "$ll"
    grep -q "^target datalayout = " "$ll"
    grep -q "^target triple = " "$ll"

    # Pure-Noqeri C11
    "$SELFHOST" emit-c "--target=${spec}" "$SRC" -o "$cfile"
    grep -q "noqeri-target: ${spec} triple=" "$cfile"
    grep -q "#define NOQERI_TARGET_BITS ${bits}" "$cfile"

    # SHLite
    "$SHLITE" check "--target=${spec}" "$SRC"
    "$SHLITE" compile "--target=${spec}" "$SRC" -o "$obj"
    test -s "$obj"

    count=$((count + 1))
  done
done

# Reject unknown target fail-closed
if "$SELFHOST" compile-llvm --target=unknown-64 "$SRC" -o "$TMP_DIR/bad.ll" 2>/dev/null; then
  echo "expected failure for unknown-64" >&2
  exit 1
fi
if "$SHLITE" compile --target=unknown-64 "$SRC" -o "$TMP_DIR/bad.o" 2>/dev/null; then
  echo "expected SHLite failure for unknown-64" >&2
  exit 1
fi

echo "multi_target_matrix_test: PASS (${count} targets x NIR/SHLite/SH-LLVM + pure-Noqeri runtime)"
