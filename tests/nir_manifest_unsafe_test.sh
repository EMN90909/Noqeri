#!/usr/bin/env bash
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
S="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
L="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/raw.noqeri" <<'NQ'
function read_raw(p: *int): int { return p[0] }
function main(): int { let value: int = 42 return read_raw(&value) }
NQ
cat > "$tmp/scoped.noqeri" <<'NQ'
function read_raw(p: *int): int { unsafe { return p[0] } }
function main(): int { let value: int = 42 return read_raw(&value) }
NQ
printf 'raw.noqeri\n' > "$tmp/raw.txt"
printf 'scoped.noqeri\n' > "$tmp/scoped.txt"
for compiler in "$S" "$L"; do
    for command in compile-manifest compile-manifest-exe; do
        rm -f "$tmp/out"
        if "$compiler" "$command" "$tmp" "$tmp/raw.txt" "$tmp/out" >"$tmp/stdout" 2>"$tmp/stderr"; then
            echo "FAIL: $compiler $command silently granted unsafe permission" >&2; exit 1
        fi
        test ! -e "$tmp/out"
        grep -q -- '-209' "$tmp/stderr"
        "$compiler" "$command" "$tmp" "$tmp/scoped.txt" "$tmp/out"
        test -s "$tmp/out"
        "$compiler" "$command" --unsafe "$tmp" "$tmp/raw.txt" "$tmp/out"
        test -s "$tmp/out"
        "$compiler" "$command" --unsafe --unsafe "$tmp" "$tmp/raw.txt" "$tmp/out"
        test -s "$tmp/out"
        if [[ "$command" == compile-manifest-exe ]]; then
            rc=0; "$tmp/out" || rc=$?
            test "$rc" -eq 42
        fi
        echo "PASS: $(basename "$compiler") $command deny by default, lexical unsafe, explicit unsafe, idempotent repeated flags"
    done
done
# The bootstrap exception requires both explicit unsafe and a specific
# compiler manifest path. It cannot be inferred from an arbitrary manifest.
for args in "--trusted-bootstrap" "--unsafe --trusted-bootstrap"; do
    if "$S" compile-manifest-exe $args "$tmp" "$tmp/raw.txt" "$tmp/out"; then
        echo "FAIL: ordinary user manifest entered trusted bootstrap" >&2; exit 1
    fi
done

# Optional NQRI runner checks the independent bootstrap CLI policy, not just
# the native executable path. A CI job points this at the built runtime.
if [[ -n "${NOQERI_NQRI_BIN:-}" ]]; then
    seed="$ROOT/Compiler/selfhost/trusted-stage1.nqri"
    rm -f "$tmp/out.nqri"
    if "$NOQERI_NQRI_BIN" compile-manifest "$seed" "$tmp" "$tmp/raw.txt" "$tmp/out.nqri" 3 >"$tmp/stdout" 2>"$tmp/stderr"; then
        echo "FAIL: NQRI manifest silently granted unsafe permission" >&2; exit 1
    fi
    test ! -e "$tmp/out.nqri"
    grep -q -- '-209' "$tmp/stderr"
    "$NOQERI_NQRI_BIN" compile-manifest --unsafe "$seed" "$tmp" "$tmp/raw.txt" "$tmp/out.nqri" 3
    test -s "$tmp/out.nqri"
    echo "PASS: NQRI manifest denies default and permits explicit unsafe"
fi
