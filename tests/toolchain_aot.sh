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
