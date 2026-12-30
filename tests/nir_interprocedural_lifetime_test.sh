#!/usr/bin/env bash
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
S="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
L="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

cat > "$tmp/borrow.noqeri" <<'NQ'
function identity(p: *int): *int { return p }
function read(p: *int): int { unsafe { return p[0] } }
function valid(): int {
    let value: int = 42
    return read(identity(&value))
}
print(valid())
NQ
cat > "$tmp/return.noqeri" <<'NQ'
function identity(p: *int): *int { return p }
function escape(): *int { let value: int = 42 return identity(&value) }
function main(): int { return 0 }
NQ
cat > "$tmp/chain.noqeri" <<'NQ'
function first(p: *int): *int { return second(p) }
function second(p: *int): *int { return p }
function escape(): *int { let value: int = 42 return first(&value) }
function main(): int { return 0 }
NQ
cat > "$tmp/store.noqeri" <<'NQ'
function capture(dst: **int, value: *int): void { unsafe { dst[0] = value } }
function escape(dst: **int): void {
    let value: int = 42
    capture(dst, &value)
}
function main(): int { return 0 }
NQ
cat > "$tmp/cell.noqeri" <<'NQ'
function bad(dst: **int): void {
    let value: int = 42
    unsafe { dst[0] = &value }
}
function main(): int { return 0 }
NQ
cat > "$tmp/cell-return.noqeri" <<'NQ'
function bad(): *int {
    let value: int = 42
    let slot: *int = &value
    let pp: **int = &slot
    unsafe { return pp[0] }
}
function main(): int { return 0 }
NQ
for compiler in "$S" "$L"; do
    "$compiler" build-exe "$tmp/borrow.noqeri" -o "$tmp/ok"
    test "$("$tmp/ok")" = 42
    for case_name in return chain store cell cell-return; do
        rm -f "$tmp/out.o"
        if "$compiler" compile "$tmp/$case_name.noqeri" "$tmp/out.o" 2>"$tmp/error"; then
            echo "FAIL: $(basename "$compiler") accepted $case_name lifetime escape" >&2; exit 1
        fi
        test ! -e "$tmp/out.o"
        grep -q -- '-942' "$tmp/error"
        echo "PASS: $(basename "$compiler") rejects $case_name lifetime escape"
    done
done
for mode in compile-llvm emit-c compile-arm64; do
    for case_name in return chain store cell cell-return; do
        if "$S" "$mode" "$tmp/$case_name.noqeri" "$tmp/out" 2>"$tmp/error"; then
            echo "FAIL: $mode accepted $case_name lifetime escape" >&2; exit 1
        fi
        grep -q -- '-942' "$tmp/error"
    done
done
echo "PASS: backend-independent lifetime gate before codegen"
