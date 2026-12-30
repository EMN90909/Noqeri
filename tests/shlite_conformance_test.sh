#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
SHLITE="${NOQERI_SHLITE_BIN:-$ROOT/build-selfhost-native/noqeri-shlite}"
STAGE4="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"

if [ ! -x "$SHLITE" ]; then
    echo "Missing standalone SHLite binary at $SHLITE; run scripts/bootstrap-native.sh first." >&2
    exit 2
fi
if [ ! -x "$STAGE4" ]; then
    echo "Missing Stage-4 selfhost binary at $STAGE4; run scripts/bootstrap-native.sh first." >&2
    exit 2
fi

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

echo "=== 1. Standalone SHLite binary size gate ==="
shlite_bytes=$(stat -c %s "$SHLITE")
stage4_bytes=$(stat -c %s "$STAGE4")
echo "noqeri-shlite=$shlite_bytes bytes, noqeri-stage4-native=$stage4_bytes bytes"
if [ "$shlite_bytes" -ge "$stage4_bytes" ]; then
    echo "FAIL: standalone noqeri-shlite ($shlite_bytes) is not smaller than noqeri-stage4-native ($stage4_bytes)!" >&2
    exit 1
fi
echo "PASS: standalone noqeri-shlite is strictly smaller than full Stage-4 compiler"

echo "=== 2. SHLite subset conformance & differential parity ==="
cat << 'EOF' > "$TMP_DIR/shlite_subset.noqeri"
function sum_squares(n: int): int {
    let arr: [int; 8] = [1, 2, 3, 4, 5, 6, 7, 8]
    let acc: int = 0
    let i: int = 0
    while i < n {
        let v: int = arr[i % 8]
        acc = acc + v * v
        i = i + 1
    }
    return acc
}
function fact(n: int): int {
    if n <= 1 { return 1 }
    return n * fact(n - 1)
}
print(sum_squares(10) + fact(5))
EOF

"$SHLITE" build-exe "$TMP_DIR/shlite_subset.noqeri" -o "$TMP_DIR/bin_shlite"
out_shlite=$("$TMP_DIR/bin_shlite" | tr -d '\r\n')

"$STAGE4" build-exe "$TMP_DIR/shlite_subset.noqeri" -o "$TMP_DIR/bin_stage4"
out_stage4=$("$TMP_DIR/bin_stage4" | tr -d '\r\n')

"$STAGE4" compile-llvm "$TMP_DIR/shlite_subset.noqeri" "$TMP_DIR/subset.ll"
clang -O2 -Wno-override-module "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/subset.ll" -o "$TMP_DIR/bin_llvm"
out_llvm=$("$TMP_DIR/bin_llvm" | tr -d '\r\n')

if [ "$out_shlite" != "$out_stage4" ] || [ "$out_shlite" != "$out_llvm" ]; then
    echo "FAIL: SHLite parity mismatch: shlite=$out_shlite stage4=$out_stage4 llvm=$out_llvm" >&2
    exit 1
fi
echo "PASS: SHLite subset parity verified across SHLite, Stage-4 NIR, and LLVM ($out_shlite)"

echo "=== 3. SHLite bit-for-bit object determinism ==="
"$SHLITE" compile "$TMP_DIR/shlite_subset.noqeri" "$TMP_DIR/det1.o"
"$SHLITE" compile "$TMP_DIR/shlite_subset.noqeri" "$TMP_DIR/det2.o"
if ! cmp -s "$TMP_DIR/det1.o" "$TMP_DIR/det2.o"; then
    echo "FAIL: SHLite compilation is not bit-for-bit deterministic!" >&2
    exit 1
fi
echo "PASS: SHLite compilation is 100% deterministic"

echo "=== 4. SHLite local imports, declared effects and fail-closed rejection ==="
cat > "$TMP_DIR/helper.noqeri" <<'EOF'
function imported(): int { return 42 }
EOF
cat > "$TMP_DIR/imported.noqeri" <<'EOF'
import "helper.noqeri"
print(imported())
EOF
"$SHLITE" build-exe "$TMP_DIR/imported.noqeri" -o "$TMP_DIR/imported"
test "$("$TMP_DIR/imported")" = 42
cat << 'EOF' > "$TMP_DIR/shlite_effect.noqeri"
effect Sensor {
    read() -> int
}
function f() -> int uses Sensor {
    return Sensor.read() + Sensor.read()
}
print(f())
EOF
cat > "$TMP_DIR/sensor.c" <<'EOF'
#include <stdint.h>
static int seq;
int64_t Sensor_read(void) { seq += 10; return seq; }
EOF
"$SHLITE" compile "$TMP_DIR/shlite_effect.noqeri" "$TMP_DIR/eff.o"
cc -O2 -no-pie "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/sensor.c" "$TMP_DIR/eff.o" -o "$TMP_DIR/eff"
test "$("$TMP_DIR/eff")" = 30
sed 's/ uses Sensor//' "$TMP_DIR/shlite_effect.noqeri" > "$TMP_DIR/bad_effect.noqeri"
if "$SHLITE" check "$TMP_DIR/bad_effect.noqeri"; then
    echo "FAIL: SHLite accepted undeclared effect" >&2; exit 1
fi
if "$SHLITE" compile --target=windows-64 "$TMP_DIR/imported.noqeri" "$TMP_DIR/wrong.o"; then
    echo "FAIL: SHLite emitted x64 Linux ELF for Windows target" >&2; exit 1
fi
echo "PASS: SHLite executed imported code and ordered declared effects; rejected undeclared effect and unsupported target"

echo "=== 5. SHLite memory-safety bounds trap enforcement ==="
"$SHLITE" build-exe "$ROOT/tests/native_bounds_oob_trap.noqeri" -o "$TMP_DIR/shlite_oob"
if "$TMP_DIR/shlite_oob" >/dev/null 2>&1; then
    echo "FAIL: SHLite failed to trap out-of-bounds array access!" >&2
    exit 1
fi
echo "PASS: SHLite bounds trap enforced"

echo "=== 6. Pure-Noqeri C11 emit-c differential parity ==="
cat << 'EOF' > "$TMP_DIR/emit_c_prog.noqeri"
function tri(n: int): int {
    let s: int = 0
    let i: int = 1
    while i <= n {
        s = s + i
        i = i + 1
    }
    return s
}
print(tri(10) + 100)
EOF
"$STAGE4" emit-c "$TMP_DIR/emit_c_prog.noqeri" "$TMP_DIR/emit_c_prog.c"
cc -std=c11 -O2 "$TMP_DIR/emit_c_prog.c" -o "$TMP_DIR/bin_c11"
out_c11=$("$TMP_DIR/bin_c11" | tr -d '\r\n')
"$SHLITE" build-exe "$TMP_DIR/emit_c_prog.noqeri" -o "$TMP_DIR/bin_c11_shlite"
out_c11_shlite=$("$TMP_DIR/bin_c11_shlite" | tr -d '\r\n')
if [ "$out_c11" != "155" ] || [ "$out_c11" != "$out_c11_shlite" ]; then
    echo "FAIL: emit-c parity mismatch: c11=$out_c11 shlite=$out_c11_shlite" >&2
    exit 1
fi
echo "PASS: Pure-Noqeri emit-c C11 parity verified ($out_c11)"

echo "=== 7. Low compile Peak RSS gate (< 35 MB) ==="
python3 - "$SHLITE" "$STAGE4" "$TMP_DIR/emit_c_prog.noqeri" "$TMP_DIR/rss.o" << 'PY'
import resource, subprocess, sys
for label, binp in [("shlite", sys.argv[1]), ("stage4", sys.argv[2])]:
    code = f"import resource, subprocess; subprocess.run([{binp!r}, 'compile', {sys.argv[3]!r}, {sys.argv[4]!r}], check=True); print(resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)"
    rss = int(subprocess.check_output([sys.executable, "-c", code]).decode().strip())
    print(f"{label}_compile_maxrss_kb={rss}")
    assert rss < 35000, f"{label} peak RSS {rss} KB exceeded 35000 KB"
PY
echo "ALL SHLITE CONFORMANCE GATES PASSED."
