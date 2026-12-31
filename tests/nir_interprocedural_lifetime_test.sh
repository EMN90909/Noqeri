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
cat > "$tmp/field-return.noqeri" <<'NQ'
record Box { p: *int }
function escape(): *int { let x: int = 42 let b: Box b.p = &x return b.p }
export function main(): int { return 0 }
NQ
cat > "$tmp/foreign-transfer.noqeri" <<'NQ'
// @tib(own=transferred)
@abi("C") extern function consume(p: *int): void
function escape(): int { let x: int = 42 consume(&x) return 0 }
export function main(): int { return 0 }
NQ
cat > "$tmp/foreign-borrow-return.noqeri" <<'NQ'
// @tib(own=borrowed,ret=borrowed)
@abi("C") extern function identify(p: *int): *int
function escape(): *int { let x: int = 42 return identify(&x) }
export function main(): int { return 0 }
NQ
cat > "$tmp/foreign-borrow-valid.noqeri" <<'NQ'
// @tib(own=borrowed,ret=borrowed)
@abi("C") extern function identify(p: *int): *int
function read(p: *int): int { unsafe { return p[0] } }
function valid(): int { let x: int = 42 return read(identify(&x)) }
print(valid())
NQ
cat > "$tmp/mock.c" <<'C'
#include <stdint.h>
int64_t* identify(int64_t* p){ return p; }
C
for compiler in "$S" "$L"; do
    "$compiler" build-exe "$tmp/borrow.noqeri" -o "$tmp/ok"
    test "$("$tmp/ok")" = 42
    "$compiler" compile "$tmp/foreign-borrow-valid.noqeri" "$tmp/borrow.o"
    cc -O2 -no-pie "$ROOT/Runtime/native/selfhost_app_rt.c" "$tmp/mock.c" "$tmp/borrow.o" -o "$tmp/foreign-ok"
    test "$("$tmp/foreign-ok")" = 42
    for case_name in return chain store cell cell-return field-return foreign-transfer foreign-borrow-return; do
        rm -f "$tmp/out.o"
        if "$compiler" compile "$tmp/$case_name.noqeri" "$tmp/out.o" 2>"$tmp/error"; then
            echo "FAIL: $(basename "$compiler") accepted $case_name lifetime escape" >&2; exit 1
        fi
        test ! -e "$tmp/out.o"
        grep -q -- '-942' "$tmp/error"
        if "$compiler" compile --unsafe "$tmp/$case_name.noqeri" "$tmp/out.o" 2>"$tmp/error"; then
            echo "FAIL: explicit unsafe bypassed $case_name lifetime escape" >&2; exit 1
        fi
        test ! -e "$tmp/out.o"
        grep -q -- '-942' "$tmp/error"
        echo "PASS: $(basename "$compiler") rejects $case_name lifetime escape"
    done
done
for mode in compile-llvm emit-c compile-arm64; do
    for case_name in return chain store cell cell-return field-return foreign-transfer foreign-borrow-return; do
        rm -f "$tmp/out"
        if "$S" "$mode" "$tmp/$case_name.noqeri" "$tmp/out" 2>"$tmp/error"; then
            echo "FAIL: $mode accepted $case_name lifetime escape" >&2; exit 1
        fi
        grep -q -- '-942' "$tmp/error"
        test ! -e "$tmp/out"
    done
done
echo "PASS: backend-independent lifetime gate before codegen"
