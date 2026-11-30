#!/usr/bin/env sh
set -eu
NQ="$1"
ROOT="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
TMP="${TMPDIR:-/tmp}/noqeri-toolchain-aot-$$"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP"
"$NQ" build "$ROOT/examples/hello.noqeri" "$TMP/hello.ll" -O0 --isa=generic
"$NQ" build "$ROOT/examples/hello.noqeri" "$TMP/hello.s" -O3 --isa=generic --thinlto
"$NQ" build-exe "$ROOT/examples/hello.noqeri" "$TMP/hello" -O2 --isa=generic --static
grep -q 'target triple' "$TMP/hello.ll"
grep -q 'define .*@noqeri_entry' "$TMP/hello.ll"
test -x "$TMP/hello"
"$TMP/hello" | grep -q 'Hello from noqeri'
# Loom's section GC must retain the generated ABI entry and host entrypoint.
# Runtime helpers are reached from noqeri_entry and therefore remain live too.
if command -v nm >/dev/null 2>&1; then
    nm -g "$TMP/hello" | grep -Eq '[[:space:]](T|t)[[:space:]]noqeri_entry$'
    nm -g "$TMP/hello" | grep -Eq '[[:space:]](T|t)[[:space:]]main$'
fi
# Literal shell metacharacters must be passed as path data, never interpreted.
WEIRD="$TMP/hello \$(printf unexpected).ll"
"$NQ" build "$ROOT/examples/hello.noqeri" "$WEIRD" -O0 --isa=generic
test -f "$WEIRD"
if [ "$(uname -s)" = Linux ] && command -v ld.lld >/dev/null 2>&1; then
    "$NQ" build-exe "$ROOT/examples/hello.noqeri" "$TMP/hello-thin" -O3 --isa=generic --thinlto --static
    "$TMP/hello-thin" | grep -q 'Hello from noqeri'
    test -d "$TMP/.noqeri-thinlto-cache" || {
        echo "ThinLTO cache directory was not created" >&2
        exit 1
    }
fi
