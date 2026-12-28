#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAGE0_BIN="${NOQERI_STAGE0_BIN:-$ROOT/build-werror/noqeri}"
SELFHOST_BIN="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
SRC="$ROOT/tests/native_named_local_promotion.noqeri"
EXPECTED="$(printf '%s\n' 1000 1000 43)"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

if [ -x "$STAGE0_BIN" ]; then
  if command -v node >/dev/null 2>&1 && (command -v clang++ >/dev/null 2>&1 || command -v c++ >/dev/null 2>&1); then
    AOT_OUT="$TMP_DIR/aot-named-local"
    CXX_BIN="c++"
    if command -v clang++ >/dev/null 2>&1; then
      CXX_BIN="clang++"
    fi
    node "$ROOT/scripts/native-build.mjs" "$SRC" "$AOT_OUT" --compiler="$STAGE0_BIN" --cxx="$CXX_BIN" --opt=-O3 >/dev/null
    ACTUAL="$("$AOT_OUT")"
    if [ "$ACTUAL" != "$EXPECTED" ]; then
      printf 'Direct LLVM AOT mismatch:\nexpected:\n%s\nactual:\n%s\n' "$EXPECTED" "$ACTUAL" >&2
      exit 1
    fi
  fi

  RUN_ACTUAL="$("$STAGE0_BIN" run "$SRC")"
  if [ "$RUN_ACTUAL" != "$EXPECTED" ]; then
    printf 'Stage-0 NIR run mismatch:\nexpected:\n%s\nactual:\n%s\n' "$EXPECTED" "$RUN_ACTUAL" >&2
    exit 1
  fi
fi

if [ -x "$SELFHOST_BIN" ]; then
  SH_SRC="$TMP_DIR/sh_entry.noqeri"
  cat > "$SH_SRC" <<'EOF'
function main(): int {
    let referenced: int = 41
    let ptr: *int = &referenced
    unsafe {
        *ptr = 43
    }
    if referenced == 43 { return 0 }
    return 1
}
EOF
  SH_OUT="$TMP_DIR/sh-named-local"
  "$SELFHOST_BIN" build-exe "$SH_SRC" -o "$SH_OUT"
  "$SH_OUT"
fi

echo "direct_llvm_entry_regression: PASS"
