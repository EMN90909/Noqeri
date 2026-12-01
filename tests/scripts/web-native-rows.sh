#!/usr/bin/env bash
set -euo pipefail
BIN="${1:?Usage: web-native-rows.sh NOQERI_WEB_BIN}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
"$BIN" build "$ROOT/tests/web/native-rows.noqeri" "$TMP/site"
grep -q '<tr><td>Zebra</td><td>2</td></tr><tr><td>Banana</td><td>3</td></tr>' "$TMP/site/index.html"
grep -q '<tr><td>Apple</td><td>10</td></tr>' "$TMP/site/page2/index.html"
if grep -q '<td>Other</td>' "$TMP/site/index.html"; then exit 1; fi
if grep -qi '<script' "$TMP/site/index.html"; then exit 1; fi
