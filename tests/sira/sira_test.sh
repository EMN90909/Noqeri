#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SIRA="${SIRA_BIN:-$ROOT/build-selfhost-native/sira}"
NOQERI="${NOQERI_BIN:-$ROOT/build-selfhost-native/noqeri-stage4-native}"
SIRA="$(cd "$(dirname "$SIRA")" && pwd)/$(basename "$SIRA")"
NOQERI="$(cd "$(dirname "$NOQERI")" && pwd)/$(basename "$NOQERI")"

if [ ! -x "$SIRA" ]; then
    echo "ERROR: $SIRA not found. Run scripts/bootstrap-native.sh first." >&2
    exit 1
fi

TMP_WORK="$(mktemp -d)"
trap 'rm -rf "$TMP_WORK"' EXIT

echo "=== 1. Sira Self-Test & Metadata ==="
"$SIRA" --version
"$SIRA" --selftest
"$SIRA" targets
"$SIRA" doctor

echo "=== 2. Sira Project Scaffolding (new --app, new --lib, init) ==="
cd "$TMP_WORK"
"$SIRA" new demo_app --app
test -f demo_app/project.nqon
test -f demo_app/src/main.noqeri
test -f demo_app/tests/basic_test.noqeri

"$SIRA" new demo_lib --lib
test -f demo_lib/project.nqon
test -f demo_lib/src/lib.noqeri

mkdir init_app && (cd init_app && "$SIRA" init)
test -f init_app/project.nqon
test -f init_app/src/main.noqeri

echo "=== 3. Cold vs Warm Cache vs Incremental Rebuild ==="
cd "$TMP_WORK/demo_app"
t_cold_start=$(date +%s%N)
cold_out=$("$SIRA" build)
t_cold_end=$(date +%s%N)
echo "$cold_out"
echo "$cold_out" | grep -q "Compiled demo_app"

t_warm_start=$(date +%s%N)
warm_out=$("$SIRA" build)
t_warm_end=$(date +%s%N)
echo "$warm_out"
echo "$warm_out" | grep -q "Cached demo_app"

# Edit source -> must invalidate cache and recompile
printf 'export function main(): int {\n    let x: int = 7\n    return x - 7\n}\n' > src/main.noqeri
t_inc_start=$(date +%s%N)
inc_out=$("$SIRA" build)
t_inc_end=$(date +%s%N)
echo "$inc_out"
echo "$inc_out" | grep -q "Compiled demo_app"

cold_ms=$(( (t_cold_end - t_cold_start) / 1000000 ))
warm_ms=$(( (t_warm_end - t_warm_start) / 1000000 ))
inc_ms=$(( (t_inc_end - t_inc_start) / 1000000 ))
echo "SIRA_BENCH_MS cold=${cold_ms} warm=${warm_ms} incremental=${inc_ms}"

echo "=== 4. Run, Test, Check, Fmt, JSON, SHLite, Clean ==="
"$SIRA" check
"$SIRA" run
"$SIRA" test
"$SIRA" fmt
"$SIRA" fmt --check
json_out=$("$SIRA" build --json)
echo "$json_out" | grep -q '"status":"ok"'
"$SIRA" build --profile=shlite
test -x target/linux/shlite/demo_app
./target/linux/shlite/demo_app

# Unified noqeri CLI parity
"$NOQERI" build --json | grep -q '"cached":true'
"$NOQERI" sira --selftest

"$SIRA" clean
test ! -d target

echo "=== 5. Library Build & Unsupported Target Rejection ==="
(cd "$TMP_WORK/demo_lib" && "$SIRA" build --lib && test -f target/linux/debug/demo_lib.o)
if "$SIRA" build --target=riscv64 2>/dev/null; then
    echo "ERROR: riscv64 should be rejected as unsupported" >&2
    exit 1
fi

echo "=== 6. Cross-Compilation (arm64) & Emulation ==="
if command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then
    "$SIRA" build --target=arm64
    test -x target/arm64/debug/demo_app
    readelf -h target/arm64/debug/demo_app | grep -q "AArch64"
    if command -v qemu-aarch64 >/dev/null 2>&1; then
        qemu-aarch64 target/arm64/debug/demo_app
    elif command -v qemu-aarch64-static >/dev/null 2>&1; then
        qemu-aarch64-static target/arm64/debug/demo_app
    fi
else
    echo "SKIP: aarch64-linux-gnu-gcc not installed"
fi

echo "=== 7. Packaging (tar.gz & deb) ==="
"$SIRA" package --format tar.gz
test -f dist/demo_app-0.1.0-linux.tar.gz
tar -tzf dist/demo_app-0.1.0-linux.tar.gz | grep -q "bin/demo_app"

if command -v dpkg-deb >/dev/null 2>&1; then
    "$SIRA" package --format deb
    test -f dist/demo_app_0.1.0_amd64.deb
    dpkg-deb --info dist/demo_app_0.1.0_amd64.deb | grep -q "Package: demo-app"
fi

echo "=== 8. Stashes Dependency Commands & Install/Uninstall ==="
"$SIRA" add noqeri-json 0.1.6
test -f noqeri.lock
"$SIRA" tree | grep -q "noqeri-json"
"$SIRA" remove noqeri-json
"$SIRA" update

PFX="$TMP_WORK/prefix"
"$SIRA" install --prefix "$PFX"
test -x "$PFX/bin/demo_app"
"$SIRA" uninstall --prefix "$PFX"
test ! -e "$PFX/bin/demo_app"

echo "=== 9. Sira Self-Host Reproducibility & Extended Target Rejection ==="
for bad_tgt in riscv64 freebsd cuda spirv; do
    if "$SIRA" build --target "$bad_tgt" >/dev/null 2>&1; then
        echo "FAIL: unsupported target $bad_tgt should have been rejected" >&2
        exit 1
    fi
done
if [ -n "${NOQERI_BIN:-}" ] && [ -x "${NOQERI_BIN:-}" ]; then
    "$NOQERI_BIN" compile-manifest --unsafe "$ROOT" "$ROOT/Tools/sira/sira-sources.txt" "$TMP_WORK/sira_b1.o"
    "$NOQERI_BIN" compile-manifest --unsafe "$ROOT" "$ROOT/Tools/sira/sira-sources.txt" "$TMP_WORK/sira_b2.o"
    cmp -s "$TMP_WORK/sira_b1.o" "$TMP_WORK/sira_b2.o"
    echo "Sira self-host object reproducible: $(sha256sum "$TMP_WORK/sira_b1.o" | awk '{print $1}')"
fi

echo "=== 10. Nested Manifest, Tasks Runner, Duplicate Rejection & Zero-Libc Check ==="
if readelf -l "$SIRA" 2>/dev/null | grep -q "INTERP"; then
    echo "FAIL: Sira binary must be zero-libc ET_EXEC (no PT_INTERP)" >&2
    exit 1
fi
mkdir -p "$TMP_WORK/ws_test/src"
cat > "$TMP_WORK/ws_test/src/main.noqeri" <<'EOF'
export function main(): int { return 0 }
EOF
cat > "$TMP_WORK/ws_test/project.nqon" <<'EOF'
project {
  name: "ws_test"
  version: "0.2.0"
  kind: "app"
}
workspace {
  members: ["crates/a", "crates/b"]
}
dependencies {
  noqeri-json: "0.1.6"
}
target "linux" {
  opt: "release"
}
tasks {
  hello: "echo SIRA_TASK_OK"
}
EOF
(cd "$TMP_WORK/ws_test" && "$SIRA" check && "$SIRA" task hello | grep -q "SIRA_TASK_OK")
cat > "$TMP_WORK/ws_test/project.nqon" <<'EOF'
name: "ws_test"
name: "dup_fail"
version: "0.2.0"
kind: "app"
EOF
if (cd "$TMP_WORK/ws_test" && "$SIRA" check >/dev/null 2>&1); then
    echo "FAIL: duplicate manifest field should be rejected" >&2
    exit 1
fi

echo "ALL SIRA TESTS PASSED."
