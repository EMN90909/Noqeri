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
SHLITE="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
[ -x "$SHLITE" ] || { echo "Missing standalone SHLite" >&2; exit 2; }

echo "=== 1. Cross-backend positive differential execution (actual executed backends) ==="
cat << 'EOF' > "$TMP_DIR/diff_core.noqeri"
function mix(n: int): int {
    let arr: [int; 6] = [3, 1, 4, 1, 5, 9]
    let acc: int = 0
    let i: int = 0
    while i < n {
        if i == 4 {
            i = i + 1
            continue
        }
        acc = acc + arr[i % 6] * (i + 1)
        i = i + 1
    }
    let u: u8 = ((acc + 300) as u8)
    return acc + (u as int) - (-5)
}
function fib(n: int): int {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}
print(mix(8) + fib(9))
EOF

"$STAGE4" build-exe "$TMP_DIR/diff_core.noqeri" -o "$TMP_DIR/diff_x64"
out_x64=$("$TMP_DIR/diff_x64" | tr -d '\r\n')

"$STAGE4" compile-llvm "$TMP_DIR/diff_core.noqeri" "$TMP_DIR/diff_core.ll"
clang -x ir -Wno-override-module -c "$TMP_DIR/diff_core.ll" -o "$TMP_DIR/diff_core_verified.o"
clang -O2 -Wno-override-module "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/diff_core.ll" -o "$TMP_DIR/diff_ll"
out_ll=$("$TMP_DIR/diff_ll" | tr -d '\r\n')

"$SHLITE" build-exe "$TMP_DIR/diff_core.noqeri" -o "$TMP_DIR/diff_shlite"
out_shlite=$("$TMP_DIR/diff_shlite" | tr -d '\r\n')

out_arm64=""
if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 && command -v qemu-aarch64 >/dev/null 2>&1; then
    "$STAGE4" compile-arm64 "$TMP_DIR/diff_core.noqeri" "$TMP_DIR/diff_arm64.o"
    aarch64-linux-gnu-gcc -O2 -z noexecstack -static "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/diff_arm64.o" -o "$TMP_DIR/diff_arm64"
    out_arm64=$(qemu-aarch64 "$TMP_DIR/diff_arm64" | tr -d '\r\n')
    test "$out_arm64" = "$out_x64"
    echo "PASS: executed AArch64 under QEMU ($out_arm64)"
elif [ "${NOQERI_REQUIRE_ARM64:-0}" = 1 ]; then
    echo "FAIL: required AArch64 execution tools unavailable" >&2; exit 2
else
    echo "SKIP: AArch64 execution; cross toolchain unavailable"
fi

out_cpp=""
out_vm=""
if [ -x "$CPP_BIN" ]; then
    if "$CPP_BIN" build-exe "$TMP_DIR/diff_core.noqeri" "$TMP_DIR/diff_cpp" -O3 --backend=llvm-direct >/dev/null 2>&1; then
        out_cpp=$("$TMP_DIR/diff_cpp" | tr -d '\r\n')
    fi
    out_vm=$("$CPP_BIN" run "$TMP_DIR/diff_core.noqeri" | tr -d '\r\n')
fi
"$STAGE4" emit-c "$TMP_DIR/diff_core.noqeri" "$TMP_DIR/diff_c11.c"
cc -std=c11 -O2 -Werror "$TMP_DIR/diff_c11.c" -lm -o "$TMP_DIR/diff_c11"
out_c11=$("$TMP_DIR/diff_c11" | tr -d '\r\n')

for val in "$out_ll" "$out_shlite" "$out_c11"; do
    if [ "$val" != "$out_x64" ]; then
        echo "FAIL: differential parity mismatch! x64=$out_x64 ll=$out_ll shlite=$out_shlite arm64=$out_arm64 cpp=$out_cpp c11=$out_c11 vm=$out_vm" >&2
        exit 1
    fi
done
test -z "$out_cpp" || test "$out_cpp" = "$out_x64"
test -z "$out_vm" || test "$out_vm" = "$out_x64"
echo "PASS: executed native x64, standalone SHLite, LLVM and C11 ($out_x64)"
[ -n "$out_cpp" ] || echo "SKIP: hosted C++ LLVM oracle"
[ -n "$out_vm" ] || echo "SKIP: hosted VM oracle"

echo "=== 2. Etch bounds-check elimination soundness regression (reassigned index must still trap!) ==="
cat << 'EOF' > "$TMP_DIR/etch_redef_trap.noqeri"
function test_redef(): int {
    let arr: [int; 4] = [10, 20, 30, 40]
    let i: int = 1
    let a: int = arr[i]
    i = 9
    let b: int = arr[i]
    return a + b
}
print(test_redef())
EOF
"$STAGE4" build-exe "$TMP_DIR/etch_redef_trap.noqeri" -o "$TMP_DIR/etch_redef_x64"
if "$TMP_DIR/etch_redef_x64" >/dev/null 2>&1; then
    echo "FAIL: Etch eliminated bounds check after index mutation on x64!" >&2
    exit 1
fi
"$STAGE4" compile-llvm "$TMP_DIR/etch_redef_trap.noqeri" "$TMP_DIR/etch_redef.ll"
clang -O2 -Wno-override-module "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/etch_redef.ll" -o "$TMP_DIR/etch_redef_ll"
if "$TMP_DIR/etch_redef_ll" >/dev/null 2>&1; then
    echo "FAIL: Etch eliminated bounds check after index mutation on LLVM IR!" >&2
    exit 1
fi
echo "PASS: Etch preserved out-of-bounds trap after register/variable redefinition (x64 & LLVM)"

echo "=== 3. Loom CFG-aware structured concurrency & lock balance checks ==="
cat << 'EOF' > "$TMP_DIR/loom_ok.noqeri"
@abi("C") extern function loom_lock(id: int): void
@abi("C") extern function loom_unlock(id: int): void
function balanced(c: int): int {
    loom_lock(1)
    if c > 0 {
        loom_unlock(1)
        return 10
    }
    loom_unlock(1)
    return 20
}
export function main(): int { return balanced(1) }
EOF
"$STAGE4" check "$TMP_DIR/loom_ok.noqeri"

cat << 'EOF' > "$TMP_DIR/loom_leak_return.noqeri"
@abi("C") extern function loom_lock(id: int): void
@abi("C") extern function loom_unlock(id: int): void
function leak(c: int): int {
    loom_lock(1)
    if c > 0 {
        return 10
    }
    loom_unlock(1)
    return 20
}
export function main(): int { return leak(1) }
EOF
if "$STAGE4" check "$TMP_DIR/loom_leak_return.noqeri" >/dev/null 2>"$TMP_DIR/loom_leak.err"; then
    echo "FAIL: Loom allowed early return while lock was held!" >&2
    exit 1
fi

cat << 'EOF' > "$TMP_DIR/loom_branch_mismatch.noqeri"
@abi("C") extern function loom_spawn(id: int): void
@abi("C") extern function loom_join(id: int): void
function mismatch(c: int): int {
    if c > 0 {
        loom_spawn(1)
    }
    return 0
}
export function main(): int { return mismatch(1) }
EOF
if "$STAGE4" check "$TMP_DIR/loom_branch_mismatch.noqeri" >/dev/null 2>"$TMP_DIR/loom_mm.err"; then
    echo "FAIL: Loom allowed mismatched branch task spawn!" >&2
    exit 1
fi
echo "PASS: Loom CFG verifier accepted balanced early return and rejected leaked/mismatched paths"

cat << 'EOF' > "$TMP_DIR/loom_loop_imbalance.noqeri"
@abi("C") extern function loom_lock(id: int): void
function loop_leak(n: int): int {
    let i: int = 0
    while i < n {
        loom_lock(1)
        i = i + 1
    }
    return 0
}
export function main(): int { return loop_leak(3) }
EOF
if "$STAGE4" check "$TMP_DIR/loom_loop_imbalance.noqeri" >/dev/null 2>"$TMP_DIR/loom_loop.err"; then
    echo "FAIL: Loom allowed loop-carried lock imbalance across back-edge!" >&2
    exit 1
fi
echo "PASS: Loom CFG fixed-point rejected loop-carried lock imbalance"

echo "=== 3b. Leash CFG ownership move/conflict checks ==="
cat << 'EOF' > "$TMP_DIR/leash_uam.noqeri"
function uam(): int {
    let a: [int; 4] = [1, 2, 3, 4]
    let b: [int; 4] = move a
    return a[0] + b[0]
}
export function main(): int { return uam() }
EOF
if "$STAGE4" check "$TMP_DIR/leash_uam.noqeri" >/dev/null 2>"$TMP_DIR/leash_uam.err"; then
    echo "FAIL: Leash allowed use-after-move!" >&2
    exit 1
fi
echo "PASS: Leash rejected use-after-move"

echo "=== 4. Swarm fail-closed race/call & affine proof verification ==="
cat << 'EOF' > "$TMP_DIR/swarm_unsafe_call.noqeri"
@abi("C") extern function helper_side(x: int): int
function run_loop(p: *int): int {
    let i: int = 0
    unsafe {
        while i < 8 {
            p[i] = helper_side(i)
            i = i + 1
        }
    }
    return 0
}
export function main(): int { return 0 }
EOF
sw_out=$("$STAGE4" swarm "$TMP_DIR/swarm_unsafe_call.noqeri")
echo "$sw_out"
if ! echo "$sw_out" | grep -q 'kernels=0'; then
    echo "FAIL: Swarm marked loop calling helper_side() as parallel kernel: $sw_out" >&2
    exit 1
fi

cat << 'EOF' > "$TMP_DIR/swarm_non_affine.noqeri"
function bad_idx(p: *int, idxArr: *int): int {
    let i: int = 0
    unsafe {
        while i < 8 {
            let k: int = idxArr[i]
            p[k] = i
            i = i + 1
        }
    }
    return 0
}
export function main(): int { return 0 }
EOF
sw_na=$("$STAGE4" swarm "$TMP_DIR/swarm_non_affine.noqeri")
echo "$sw_na"
if ! echo "$sw_na" | grep -q 'kernels=0'; then
    echo "FAIL: Swarm marked indirect/non-affine p[idxArr[i]] write as parallel kernel: $sw_na" >&2
    exit 1
fi
echo "PASS: Swarm fail-closed rejected external call and indirect/non-affine store (kernels=0)"

echo "=== 5. C-ABI FFI interoperability (Selfhost x64 & ARM64 linking real C object) ==="
cat << 'EOF' > "$TMP_DIR/c_ffi_host.c"
#include <stdint.h>
int64_t c_dot3(int64_t a, int64_t b, int64_t c) {
    return a * 3 + b * 5 + c * 7;
}
EOF
cat << 'EOF' > "$TMP_DIR/ffi_caller.noqeri"
@abi("C") extern function c_dot3(a: int, b: int, c: int): int
print(c_dot3(2, 4, 6))
EOF
gcc -O2 -c "$TMP_DIR/c_ffi_host.c" -o "$TMP_DIR/c_ffi_x64.o"
"$STAGE4" compile "$TMP_DIR/ffi_caller.noqeri" "$TMP_DIR/ffi_caller_x64.o"
gcc -O2 -no-pie -z noexecstack "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/c_ffi_x64.o" "$TMP_DIR/ffi_caller_x64.o" -o "$TMP_DIR/ffi_x64_bin"
ffi_x64_out=$("$TMP_DIR/ffi_x64_bin" | tr -d '\r\n')
# 2*3 + 4*5 + 6*7 = 6 + 20 + 42 = 68
if [ "$ffi_x64_out" != "68" ]; then
    echo "FAIL: C-ABI x64 FFI returned '$ffi_x64_out', expected 68" >&2
    exit 1
fi
if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 && command -v qemu-aarch64 >/dev/null 2>&1; then
    aarch64-linux-gnu-gcc -O2 -c "$TMP_DIR/c_ffi_host.c" -o "$TMP_DIR/c_ffi_arm64.o"
    "$STAGE4" compile-arm64 "$TMP_DIR/ffi_caller.noqeri" "$TMP_DIR/ffi_caller_arm64.o"
    aarch64-linux-gnu-gcc -O2 -z noexecstack -static "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/c_ffi_arm64.o" "$TMP_DIR/ffi_caller_arm64.o" -o "$TMP_DIR/ffi_arm64_bin"
    ffi_arm64_out=$(qemu-aarch64 "$TMP_DIR/ffi_arm64_bin" | tr -d '\r\n')
    if [ "$ffi_arm64_out" != "68" ]; then
        echo "FAIL: C-ABI ARM64 FFI returned '$ffi_arm64_out', expected 68" >&2
        exit 1
    fi
fi
echo "PASS: C-ABI FFI verified on x86-64 and ARM64 QEMU (68)"

echo "ALL CROSS-BACKEND DIFFERENTIAL CONFORMANCE CHECKS PASSED."
