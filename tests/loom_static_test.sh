#!/usr/bin/env sh
set -eu
NQ="$1"
ROOT="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
TMP="${TMPDIR:-/tmp}/noqeri-loom-static-$$"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP"
"$NQ" build-exe "$ROOT/examples/hello.noqeri" "$TMP/hello" --backend=c --static -O3
test -x "$TMP/hello"
if command -v ldd >/dev/null 2>&1; then
    if ldd "$TMP/hello" 2>&1 | grep -qv 'not a dynamic executable'; then
        echo "Loom output unexpectedly has dynamic dependencies" >&2
        ldd "$TMP/hello" >&2 || true
        exit 1
    fi
fi
"$TMP/hello" | grep -q 'Hello from noqeri'
echo "Loom standalone static binary passed"
