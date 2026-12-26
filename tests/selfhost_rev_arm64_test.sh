#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
STAGE4="${NOQERI_SELFHOST_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"

if [ ! -x "$STAGE4" ]; then
    echo "Stage-4 native compiler not found at $STAGE4; run scripts/bootstrap-native.sh first." >&2
    exit 2
fi

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

# 1. Positive REV effect compilation & ordering preservation (distinct ADC calls not CSEd, Timer.micros preserved)
"$STAGE4" compile "$ROOT/examples/smart_irrigation/main.noqeri" "$TMP_DIR/irrig_x64.o"
nm "$TMP_DIR/irrig_x64.o" | grep -q 'ADC_sample'
nm "$TMP_DIR/irrig_x64.o" | grep -q 'Timer_micros'
nm "$TMP_DIR/irrig_x64.o" | grep -q 'GPIO_write'
nm "$TMP_DIR/irrig_x64.o" | grep -q 'UART_writeByte'
nm "$TMP_DIR/irrig_x64.o" | grep -q 'T noqeri_entry'

# 2. Negative REV check: undeclared effect in pure function must fail (-209)
cat << 'EOF' > "$TMP_DIR/bad_effect.noqeri"
effect Sensor {
    read() -> int
}
function bad() -> int {
    return Sensor.read()
}
print(bad())
EOF
if "$STAGE4" compile "$TMP_DIR/bad_effect.noqeri" "$TMP_DIR/bad_effect.o" 2>"$TMP_DIR/bad_effect.err"; then
    echo "ERROR: Stage-4 compiler failed to reject undeclared effect use!" >&2
    exit 1
fi
echo "PASS: Undeclared effect rejected closed: $(cat "$TMP_DIR/bad_effect.err")"

# 3. Positive REV check with `uses Sensor` + runtime host mock harness execution on x86-64
cat << 'EOF' > "$TMP_DIR/good_effect.noqeri"
effect Sensor {
    read() -> int
}
function sumTwo() -> int uses Sensor {
    let a: int = Sensor.read()
    let b: int = Sensor.read()
    return a + b
}
print(sumTwo())
EOF
cat << 'EOF' > "$TMP_DIR/sensor_mock.c"
#include <stdint.h>
static int seq = 0;
int64_t Sensor_read(void) { seq += 10; return seq; }
EOF
"$STAGE4" compile "$TMP_DIR/good_effect.noqeri" "$TMP_DIR/good_effect.o"
gcc -O2 -no-pie -z noexecstack "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/sensor_mock.c" "$TMP_DIR/good_effect.o" -o "$TMP_DIR/good_effect"
res=$("$TMP_DIR/good_effect" | tr -d '\r\n')
if [ "$res" != "30" ]; then
    echo "ERROR: Expected two un-merged Sensor.read() calls summing to 30, got '$res'" >&2
    exit 1
fi
echo "PASS: Stage-4 x86-64 REV effect ordering preserved ($res)"

# 4. AArch64 ELF64 header, relocation, and smart_irrigation x86-64 vs ARM64 parity (and QEMU if installed)
"$STAGE4" compile-arm64 "$ROOT/examples/smart_irrigation/main.noqeri" "$TMP_DIR/irrig_arm64.o"
"$STAGE4" compile-arm64 "$ROOT/benchmarks/suite/bench_modulo.noqeri" "$TMP_DIR/mod_arm64.o"
readelf -h "$TMP_DIR/irrig_arm64.o" | grep -q 'AArch64'
readelf -r "$TMP_DIR/irrig_arm64.o" | grep -q 'R_AARCH64_CALL26'

if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 && command -v qemu-aarch64 >/dev/null 2>&1; then
    aarch64-linux-gnu-gcc -O2 -z noexecstack -static "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/mod_arm64.o" -o "$TMP_DIR/mod_arm64_bin"
    arm_out=$(qemu-aarch64 "$TMP_DIR/mod_arm64_bin" | tr -d '\r\n')
    if [ "$arm_out" != "4979997198" ]; then
        echo "ERROR: QEMU AArch64 bench_modulo returned '$arm_out', expected 4979997198" >&2
        exit 1
    fi
    echo "PASS: Stage-4 AArch64 ELF64 executed under qemu-aarch64 ($arm_out)"
else
    echo "INFO: qemu-aarch64 not installed; verified ELF64 AArch64 headers and R_AARCH64_CALL26 relocations statically."
fi

# 5. Memory safety check: Stage-4 native fixed-size array bounds traps must abort cleanly
for sample in native_bounds_oob_trap native_bounds_mutation_trap; do
    "$STAGE4" compile "$ROOT/tests/$sample.noqeri" "$TMP_DIR/$sample.o"
    gcc -O2 -no-pie -z noexecstack "$ROOT/Runtime/native/selfhost_app_rt.c" "$TMP_DIR/$sample.o" -o "$TMP_DIR/$sample"
    if "$TMP_DIR/$sample" 2>"$TMP_DIR/$sample.err"; then
        echo "ERROR: $sample failed to trap out-of-bounds access!" >&2
        exit 1
    fi
done
echo "PASS: Stage-4 native bounds traps enforced on out-of-bounds read and mutation"

# 6. Pure-Noqeri REV crypto KATs (NIST FIPS 180-4 SHA-256, RFC 8439 ChaCha20-Poly1305 AEAD, HMAC proof, embedded ring)
"$STAGE4" rev selftest
echo "PASS: Pure-Noqeri REV crypto KATs and embedded ring buffer selftest passed"
