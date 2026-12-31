#!/usr/bin/env bash
# Native journal instrumentation is not yet implemented. Do not let CLI success
# imply that an uninstrumented executable really recorded/replayed effects.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
S="${1:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
L="${2:-$ROOT/build-selfhost-native/noqeri-shlite}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
printf 'print(42)\n' > "$TMP/source.noqeri"
"$S" build-exe "$TMP/source.noqeri" -o "$TMP/app"
test "$("$TMP/app")" = 42
reject() {
    local rc=0
    "$@" >"$TMP/stdout" 2>"$TMP/stderr" || rc=$?
    test "$rc" = 2
    grep -Fq 'REV journal instrumentation unavailable' "$TMP/stderr"
    test ! -s "$TMP/stdout"
}
for c in "$S" "$L"; do
    reject "$c" build-exe --rev "$TMP/source.noqeri" -o "$TMP/unsupported"
    test ! -e "$TMP/unsupported"
done
reject "$S" rev record "$TMP/trace" "$TMP/app"
test ! -e "$TMP/trace"
reject "$S" rev replay "$TMP/trace" "$TMP/app"
printf invalid > "$TMP/trace"
reject "$S" rev replay "$TMP/trace" "$TMP/app"
echo "PASS: 5 unsupported native REV journal paths reject without executing or creating an artifact"
