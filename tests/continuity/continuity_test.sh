#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
COMPILER="${1:-$ROOT_DIR/build-selfhost-native/noqeri-stage4-native}"

if [ ! -x "$COMPILER" ]; then
  echo "error: compiler binary not found at $COMPILER" >&2
  exit 1
fi

echo "[continuity_test] 1. Running continuity selftest..."
"$COMPILER" continuity selftest

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

cat > "$TMP_DIR/pure_ok.noqeri" <<'EOF'
function add(a: int, b: int): int {
    return a + b
}

export function main(): int {
    return add(20, 22)
}
EOF

echo "[continuity_test] 2. Checking pure program..."
CHECK_OUT="$("$COMPILER" check "$TMP_DIR/pure_ok.noqeri")"
echo "$CHECK_OUT"
echo "$CHECK_OUT" | grep -q "continuity=ok"

echo "[continuity_test] 3. Running continuity inspect on pure program..."
"$COMPILER" continuity inspect "$TMP_DIR/pure_ok.noqeri"

if [ -f "$ROOT_DIR/tests/irrig.noqeri" ]; then
  echo "[continuity_test] 4. Running continuity inspect on tests/irrig.noqeri..."
  "$COMPILER" continuity inspect "$ROOT_DIR/tests/irrig.noqeri"
fi

echo "[continuity_test] ALL PASSED"
