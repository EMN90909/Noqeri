#!/usr/bin/env bash
set -euo pipefail
BIN="${1:?Usage: web-declarative-controls.sh NOQERI_WEB_BIN}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
"$BIN" build "$ROOT/tests/web/declarative-controls.noqeri" "$TMP/site"
grep -q 'command="show-modal"' "$TMP/site/index.html"
grep -q '<dialog' "$TMP/site/index.html"
grep -q 'popover="auto"' "$TMP/site/index.html"
grep -q '<datalist' "$TMP/site/index.html"
grep -q '<meter' "$TMP/site/index.html"
grep -q '<details>' "$TMP/site/index.html"
if grep -E '<script|javascript:' "$TMP/site/index.html"; then exit 1; fi
for attr in 'command: "--custom"' 'onclick: "alert(1)"' 'popover: "bad"'; do
  printf 'route "/" { button %s {} }\n' "$attr" > "$TMP/rejected.noqeri"
  if "$BIN" build "$TMP/rejected.noqeri" "$TMP/rejected"; then
    echo "Unsafe/unsupported attribute accepted: $attr" >&2; exit 1
  fi
done
