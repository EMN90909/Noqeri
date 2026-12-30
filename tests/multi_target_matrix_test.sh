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

# Native SHLite advertises only its executable target; full targets are descriptors.
"$SELFHOST" targets > "$TMP_DIR/sh_targets.txt"
"$SHLITE" targets > "$TMP_DIR/lite_targets.txt"
grep -Fxq "linux-64" "$TMP_DIR/lite_targets.txt"
test "$(wc -l < "$TMP_DIR/lite_targets.txt")" -eq 1
test "$(wc -l < "$TMP_DIR/sh_targets.txt")" -eq 26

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

    if [[ "$bits" = 16 || "$bits" = 8 || "$spec" = macos-32 ]]; then
      if "$SELFHOST" compile-llvm "--target=${spec}" "$SRC" -o "$ll"; then exit 1; fi
      if "$SELFHOST" emit-c "--target=${spec}" "$SRC" -o "$cfile"; then exit 1; fi
      echo "UNQUALIFIED ABI (rejected): $spec"
      continue
    fi
    # SH LLVM (emission, not execution)
    "$SELFHOST" compile-llvm "--target=${spec}" "$SRC" -o "$ll"
    grep -q "^target datalayout = " "$ll"
    test "$(grep -c "^target triple = " "$ll")" -eq 1

    # Pure-Noqeri C11
    "$SELFHOST" emit-c "--target=${spec}" "$SRC" -o "$cfile"
    grep -q "noqeri-target: ${spec} triple=" "$cfile"
    grep -q "#define NOQERI_TARGET_BITS ${bits}" "$cfile"

    # Reject silently mislabeled native objects.
    if [[ "$spec" = linux-64 ]]; then
      "$SHLITE" compile "--target=${spec}" "$SRC" -o "$obj"
      readelf -h "$obj" | grep -q 'X86-64'
    else
      if "$SHLITE" compile "--target=${spec}" "$SRC" -o "$obj"; then exit 1; fi
    fi

    count=$((count + 1))
  done
done

for spec in linux-arm64 macos-arm64; do
  "$SELFHOST" compile-llvm "--target=${spec}" "$SRC" -o "$TMP_DIR/$spec.ll"
  test "$(grep -c '^target triple = ' "$TMP_DIR/$spec.ll")" -eq 1
  grep -Eq '^target triple = "(aarch64|arm64)-' "$TMP_DIR/$spec.ll"
  "$SELFHOST" emit-c "--target=${spec}" "$SRC" -o "$TMP_DIR/$spec.c"
  grep -q "noqeri-target: ${spec}" "$TMP_DIR/$spec.c"
done
"$SELFHOST" compile --target=linux-arm64 "$SRC" -o "$TMP_DIR/arm64.o"
readelf -h "$TMP_DIR/arm64.o" | grep -q AArch64

# Reject unknown target fail-closed
if "$SELFHOST" compile-llvm --target=unknown-64 "$SRC" -o "$TMP_DIR/bad.ll" 2>/dev/null; then
  echo "expected failure for unknown-64" >&2
  exit 1
fi
if "$SHLITE" compile --target=unknown-64 "$SRC" -o "$TMP_DIR/bad.o" 2>/dev/null; then
  echo "expected SHLite failure for unknown-64" >&2
  exit 1
fi

echo "multi_target_matrix_test: PASS (${count} hosted metadata/emission profiles; not execution qualification)"
