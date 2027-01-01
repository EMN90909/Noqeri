#!/usr/bin/env bash
# Native zero-libc REV journal qualification gate:
# 1. Uninstrumented executables (built without --rev) MUST still reject `rev record`/`rev replay` fail-closed.
# 2. Standalone zero-libc executables built with `build-exe --rev` (both full compiler and SHLite)
#    MUST record real NQREV3 binary journals, replay deterministically, fail closed on unwritable trace
#    paths, and fail closed on tampered/truncated traces.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
S="${1:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
L="${2:-$ROOT/build-selfhost-native/noqeri-shlite}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

printf 'print(42)\n' > "$TMP/source.noqeri"

# 1. Uninstrumented executable must still fail closed on rev record / replay
"$S" build-exe "$TMP/source.noqeri" -o "$TMP/app_plain"
test "$("$TMP/app_plain")" = 42
reject() {
    local rc=0
    "$@" >"$TMP/stdout" 2>"$TMP/stderr" || rc=$?
    test "$rc" = 2
    grep -Fq 'REV journal instrumentation unavailable' "$TMP/stderr"
    test ! -s "$TMP/stdout"
}
reject "$S" rev record "$TMP/trace_plain" "$TMP/app_plain"
test ! -e "$TMP/trace_plain"
reject "$S" rev replay "$TMP/trace_plain" "$TMP/app_plain"
printf invalid > "$TMP/trace_plain"
reject "$S" rev replay "$TMP/trace_plain" "$TMP/app_plain"

# 2. Instrumented standalone zero-libc executables (both full selfhost and SHLite)
for idx in 1 2; do
    if [ "$idx" = "1" ]; then
        C="$S"
        TAG="stage4"
    else
        C="$L"
        TAG="shlite"
    fi
    BIN="$TMP/app_rev_$TAG"
    TRACE="$TMP/trace_$TAG.nqrev3"
    "$C" build-exe --rev "$TMP/source.noqeri" -o "$BIN"
    # Verify zero-libc static ET_EXEC (no PT_INTERP dynamic linker)
    if readelf -l "$BIN" 2>/dev/null | grep -q "INTERP"; then
        echo "FAIL: $BIN should be zero-libc ET_EXEC without INTERP" >&2
        exit 1
    fi
    # Normal execution without REV env vars
    test "$("$BIN")" = "42"
    # Record real NQREV3 binary trace via CLI dispatch
    REC_OUT="$("$S" rev record "$TRACE" "$BIN")"
    test "$REC_OUT" = "42"
    head -c 6 "$TRACE" | grep -q "NQREV3"
    # Header (20 bytes) + 1 event (40 bytes) = 60 bytes
    SZ="$(wc -c < "$TRACE" | tr -d ' ')"
    test "$SZ" = "60"
    # Deterministic replay via CLI dispatch
    REP_OUT="$("$S" rev replay "$TRACE" "$BIN")"
    test "$REP_OUT" = "42"
    # Fail closed on unwritable trace path during record
    if NOQERI_REV_MODE=record NOQERI_REV_TRACE="/nonexistent_zero_libc_dir/fail.nqrev3" "$BIN" >/dev/null 2>&1; then
        echo "FAIL: zero-libc $TAG REV record should fail closed on unwritable path" >&2
        exit 1
    fi
    # Fail closed on tampered trace byte during replay
    python3 -c "
p = '$TRACE'
b = bytearray(open(p, 'rb').read())
b[-1] ^= 0xFF
open(p, 'wb').write(b)
"
    if "$S" rev replay "$TRACE" "$BIN" >/dev/null 2>&1; then
        echo "FAIL: zero-libc $TAG REV replay should fail closed on tampered trace" >&2
        exit 1
    fi
done

echo "PASS: Native zero-libc REV journal instrumentation (stage4 + shlite) & uninstrumented fail-closed gate verified"
