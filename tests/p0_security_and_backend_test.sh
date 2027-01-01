#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
STAGE4="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
CPP_BIN="${NOQERI_BIN:-$ROOT/build-werror/noqeri}"
[ -x "$CPP_BIN" ] || CPP_BIN="$ROOT/build/noqeri"

if [ ! -x "$STAGE4" ]; then
    echo "Missing Stage-4 selfhost compiler at $STAGE4" >&2
    exit 2
fi

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

echo "=== 1. Lexical unsafe scope enforcement (Selfhost vs C++ parity) ==="
cat << 'EOF' > "$TMP_DIR/bad_deref.noqeri"
function readPtr(p: *int): int {
    return *p
}
export function main(): int { return 0 }
EOF

cat << 'EOF' > "$TMP_DIR/bad_index.noqeri"
function readIdx(p: *int): int {
    return p[0]
}
export function main(): int { return 0 }
EOF

cat << 'EOF' > "$TMP_DIR/bad_cast.noqeri"
function castPtr(a: usize): *u8 {
    return a as *u8
}
export function main(): int { return 0 }
EOF

cat << 'EOF' > "$TMP_DIR/bad_slice.noqeri"
function slicePtr(p: *u8): []u8 {
    return slice(p, 4 as usize)
}
export function main(): int { return 0 }
EOF

for bad in bad_deref bad_index bad_cast bad_slice; do
    if "$STAGE4" check "$TMP_DIR/$bad.noqeri" >/dev/null 2>"$TMP_DIR/$bad.err"; then
        echo "FAIL: Stage-4 check accepted unscoped unsafe in $bad" >&2
        exit 1
    fi
    if "$STAGE4" compile "$TMP_DIR/$bad.noqeri" "$TMP_DIR/$bad.o" >/dev/null 2>&1; then
        echo "FAIL: Stage-4 compile accepted unscoped unsafe in $bad" >&2
        exit 1
    fi
    if "$STAGE4" compile-llvm "$TMP_DIR/$bad.noqeri" "$TMP_DIR/$bad.ll" >/dev/null 2>&1; then
        echo "FAIL: Stage-4 compile-llvm accepted unscoped unsafe in $bad" >&2
        exit 1
    fi
    if "$STAGE4" shlite check "$TMP_DIR/$bad.noqeri" >/dev/null 2>&1; then
        echo "FAIL: SHLite check accepted unscoped unsafe in $bad" >&2
        exit 1
    fi
    if [ -x "$CPP_BIN" ]; then
        if "$CPP_BIN" check --safe "$TMP_DIR/$bad.noqeri" >/dev/null 2>&1; then
            echo "FAIL: C++ oracle check --safe accepted unscoped unsafe in $bad" >&2
            exit 1
        fi
    fi
    echo "PASS: $bad rejected closed ($(tr -d '\n' < "$TMP_DIR/$bad.err"))"
done

cat << 'EOF' > "$TMP_DIR/good_unsafe.noqeri"
function roundtrip(v: int): int {
    let x: int = v
    unsafe {
        let p: *int = &x
        p[0] = *p + 7
        return p[0]
    }
}
print(roundtrip(35))
EOF
"$STAGE4" check "$TMP_DIR/good_unsafe.noqeri"
"$STAGE4" build-exe "$TMP_DIR/good_unsafe.noqeri" -o "$TMP_DIR/good_unsafe_bin"
ug_out=$("$TMP_DIR/good_unsafe_bin" | tr -d '\r\n')
if [ "$ug_out" != "42" ]; then
    echo "FAIL: good_unsafe returned '$ug_out', expected 42" >&2
    exit 1
fi
echo "PASS: Lexical unsafe { ... } block accepted and executed (42)"

echo "=== 2. LLVM emitter completeness, clang IR verification, and native NIR parity ==="
cat << 'EOF' > "$TMP_DIR/llvm_features.noqeri"
effect Clock {
    tick() -> int
}
function helper(a: int, b: int): int uses Clock {
    let arr: [int; 4] = [10, 20, 30, 40]
    let t: int = Clock.tick()
    let u8v: u8 = (a as u8)
    let negV: int = -b
    let notB: int = 0
    if !(b == 0) { notB = 1 }
    let x: int = arr[1] + (u8v as int) + negV + notB + t
    let s: []int = slice(arr)
    unsafe {
        let y: int = 100
        let py: *int = &y
        py[0] = *py + 5
        return x + *py + (len(s) as int)
    }
}
print(helper(260, 3))
EOF
cat << 'EOF' > "$TMP_DIR/clock_mock.c"
#include <stdint.h>
int64_t Clock_tick(void) { return 1000; }
EOF

"$STAGE4" compile "$TMP_DIR/llvm_features.noqeri" "$TMP_DIR/llvm_features_x64.o"
"$STAGE4" compile-llvm "$TMP_DIR/llvm_features.noqeri" "$TMP_DIR/llvm_features.ll"
clang -x ir -Wno-override-module -c "$TMP_DIR/llvm_features.ll" -o "$TMP_DIR/llvm_features_verified.o"
gcc -O2 -no-pie -z noexecstack "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/clock_mock.c" "$TMP_DIR/llvm_features_x64.o" -o "$TMP_DIR/llvm_features_x64"
clang -O2 -Wno-override-module "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/clock_mock.c" "$TMP_DIR/llvm_features.ll" -o "$TMP_DIR/llvm_features_ll"
x64_res=$("$TMP_DIR/llvm_features_x64" | tr -d '\r\n')
ll_res=$("$TMP_DIR/llvm_features_ll" | tr -d '\r\n')
# Expected: arr[1](20) + (260 as u8)(4) + (-3) + (!(3==0)->1) + tick(1000) + 105 + len(s)(4) = 1131
if [ "$x64_res" != "1131" ] || [ "$ll_res" != "1131" ]; then
    echo "FAIL: x64 vs LLVM parity mismatch: x64='$x64_res' llvm='$ll_res' expected='1131'" >&2
    exit 1
fi
echo "PASS: Selfhost NIR x86-64 vs Selfhost NIR->LLVM IR parity verified ($x64_res == $ll_res)"

cat << 'EOF' > "$TMP_DIR/unsupported_asm.noqeri"
function testAsm(): int {
    unsafe { asm("nop") }
    return 0
}
export function main(): int { return testAsm() }
EOF
if "$STAGE4" compile-llvm "$TMP_DIR/unsupported_asm.noqeri" "$TMP_DIR/unsupported_asm.ll" >/dev/null 2>"$TMP_DIR/asm.err"; then
    echo "FAIL: compile-llvm silently accepted unsupported asm opcode instead of failing closed!" >&2
    exit 1
fi
echo "PASS: compile-llvm fails closed on unsupported NIR opcode ($(tr -d '\n' < "$TMP_DIR/asm.err"))"

echo "=== 3. Native linker safety against shell metacharacters & non-ASCII filenames ==="
CANARY_NAME="pwned_canary"
EVIL_DIR="$TMP_DIR/dir ' \$(touch $CANARY_NAME) é"
mkdir -p "$EVIL_DIR"
EVIL_SRC="$EVIL_DIR/src ' ; \`touch $CANARY_NAME\` ü.noqeri"
EVIL_OUT="$EVIL_DIR/out ' ; \$(touch $CANARY_NAME) ü"
cat << 'EOF' > "$EVIL_SRC"
function run(): int {
    print(777)
    return 0
}
run()
EOF
(cd "$TMP_DIR" && "$STAGE4" build-exe "$EVIL_SRC" -o "$EVIL_OUT")
evil_res=$("$EVIL_OUT" | tr -d '\r\n')
if [ -e "$TMP_DIR/$CANARY_NAME" ] || [ -e "$ROOT/$CANARY_NAME" ]; then
    echo "FAIL: Shell expansion occurred in linker invocation! Canary created!" >&2
    exit 1
fi
if [ "$evil_res" != "777" ]; then
    echo "FAIL: Binary with special-character path produced '$evil_res', expected 777" >&2
    exit 1
fi
echo "PASS: Linker execvp immune to shell metacharacters, spaces, quotes, and UTF-8 paths"

echo "=== 4. Standalone SHLite profile conformance & fail-closed gates ==="
SHLITE="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
[ -x "$SHLITE" ] || { echo "Missing standalone SHLite" >&2; exit 2; }
cat << 'EOF' > "$TMP_DIR/shlite_ok.noqeri"
function fib(n: int): int {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}
print(fib(10))
EOF
"$SHLITE" check "$TMP_DIR/shlite_ok.noqeri"
"$SHLITE" build-exe "$TMP_DIR/shlite_ok.noqeri" -o "$TMP_DIR/shlite_ok_bin"
sl_res=$("$TMP_DIR/shlite_ok_bin" | tr -d '\r\n')
if [ "$sl_res" != "55" ]; then
    echo "FAIL: noqeri-shlite returned '$sl_res', expected 55" >&2
    exit 1
fi

cat << 'EOF' > "$TMP_DIR/shlite_bad_effect.noqeri"
effect Sensor { read() -> int }
function f(): int { return Sensor.read() }
print(f())
EOF
if "$SHLITE" check "$TMP_DIR/shlite_bad_effect.noqeri" >/dev/null 2>"$TMP_DIR/shlite_bad.err"; then
    echo "FAIL: SHLite silently accepted undeclared effect call!" >&2
    exit 1
fi
echo "PASS: SHLite compiled valid subset (55) and failed closed on undeclared effect ($(tr -d '\n' < "$TMP_DIR/shlite_bad.err"))"

echo "=== 5. REV canonical NQREV3 integrity & crypto selftest ==="
"$STAGE4" rev selftest

echo "=== 6. Leash stack-escape, Loom nested-loop, and Swarm race-rejection gates ==="
cat << 'EOF' > "$TMP_DIR/leash_escape.noqeri"
function badEscape(): *int {
    let x: int = 7
    return &x
}
export function main(): int { return 0 }
EOF
if "$STAGE4" check "$TMP_DIR/leash_escape.noqeri" >/dev/null 2>&1; then
    echo "FAIL: Leash accepted escaping stack pointer!" >&2
    exit 1
fi
echo "PASS: Leash rejected stack-pointer escape"

cat << 'EOF' > "$TMP_DIR/loom_nested.noqeri"
function lock(): void { }
function unlock(): void { }
export function nested(n: int): int {
    let i: int = 0
    while i < n {
        lock()
        let j: int = 0
        while j < 3 {
            if j == 1 { j = j + 1 continue }
            j = j + 1
        }
        unlock()
        i = i + 1
    }
    return 0
}
EOF
"$STAGE4" check "$TMP_DIR/loom_nested.noqeri" >/dev/null
echo "PASS: Loom verified nested-loop + branch lock balance"

cat << 'EOF' > "$TMP_DIR/swarm_alias.noqeri"
export function shifted(buf: *int, n: int): int {
    unsafe {
        let i: int = 1
        while i < n {
            buf[i] = buf[i - 1] + 1
            i = i + 1
        }
    }
    return 0
}
EOF
sw_out=$("$STAGE4" swarm --unsafe "$TMP_DIR/swarm_alias.noqeri" | tr -d '\r\n')
case "$sw_out" in
    *"kernels=0"*) echo "PASS: Swarm rejected loop-carried alias dependence ($sw_out)" ;;
    *) echo "FAIL: Swarm unexpectedly parallelized loop-carried dependence: $sw_out" >&2; exit 1 ;;
esac

echo "ALL P0 SECURITY AND BACKEND GATES PASSED."
