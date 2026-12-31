#!/usr/bin/env bash
set -euo pipefail
C="$1"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf 'function read(p: *int): int { return p[0] }\nexport function main(): int { return 0 }\n' >"$tmp/unsafe.noqeri"
printf 'unsafe.noqeri\n' >"$tmp/manifest.txt"
if "$C" compile-manifest "$tmp" "$tmp/manifest.txt" "$tmp/out.o" 2>"$tmp/error"; then
  echo "FAIL: C host allowed unrequested unsafe" >&2
  exit 1
fi
grep -q -- '-209' "$tmp/error"
test ! -e "$tmp/out.o"
"$C" compile-manifest --unsafe "$tmp" "$tmp/manifest.txt" "$tmp/out.o"
test -s "$tmp/out.o"
echo "PASS C host manifest explicit unsafe"
