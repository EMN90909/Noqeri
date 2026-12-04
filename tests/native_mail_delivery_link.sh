#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
compiler=$1
archive=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
"$compiler" build "$root/tests/native_mail_delivery_link.noqeri" "$tmp/link.s" -O0
"$3" "$tmp/link.s" "$root/Runtime/native/aot_runner.cpp" "$archive" -lssl -lcrypto -pthread -o "$tmp/link"
out=$("$tmp/link")
printf '%s\n' "$out"
printf '%s\n' "$out" | grep -Fx NATIVE_MAIL_DELIVERY_LINK_OK
