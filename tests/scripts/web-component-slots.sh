#!/usr/bin/env bash
set -euo pipefail
BIN="${1:?Usage: web-component-slots.sh NOQERI_WEB_BINARY}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
"$BIN" build "$ROOT/tests/web/component-slots.noqeri" "$TMP/out"
grep -q '<section><h2>Inner</h2><p>Outer</p><p>Slotted content</p></section>' "$TMP/out/index.html"
cat > "$TMP/bad.noqeri" <<'EOF'
component Empty() { div {} }
route "/" { Empty() { p { "not accepted" } } }
EOF
if "$BIN" build "$TMP/bad.noqeri" "$TMP/bad"; then echo "Unexpected slot acceptance" >&2; exit 1; fi
