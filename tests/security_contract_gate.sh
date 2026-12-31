#!/usr/bin/env sh
set -eu

NQ="${NQ:-./build/noqeri}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

reject() {
  if "$@" >/dev/null 2>&1; then
    echo "security gate accepted invalid source: $*" >&2
    exit 1
  fi
}

cat > "$TMP/raw.noqeri" <<'EOF'
function read_raw(ptr: *u32): u32 {
    return ptr[0]
}
EOF
reject "$NQ" check "$TMP/raw.noqeri"

cat > "$TMP/scoped.noqeri" <<'EOF'
function read_raw(ptr: *u32): u32 {
    unsafe { return ptr[0] }
}
EOF
"$NQ" check "$TMP/scoped.noqeri"

cat > "$TMP/abi.noqeri" <<'EOF'
extern function legacy_foreign(value: int): int
function call_legacy(): int {
    unsafe { return legacy_foreign(7) }
}
EOF
reject "$NQ" check --secure "$TMP/abi.noqeri"

cat > "$TMP/secure_abi.noqeri" <<'EOF'
@abi("C") extern function c_foreign(value: int): int
function call_foreign(): int {
    unsafe { return c_foreign(7) }
}
EOF
"$NQ" check --secure "$TMP/secure_abi.noqeri"

cat > "$TMP/unsafe_call.noqeri" <<'EOF'
@abi("C") extern function c_foreign(value: int): int
function call_foreign(): int {
    return c_foreign(7)
}
EOF
reject "$NQ" check --secure "$TMP/unsafe_call.noqeri"

cat > "$TMP/capabilities.noqeri" <<'EOF'
function fetch(): string {
    return Network.request("https://example.invalid")
}
EOF
reject "$NQ" check "$TMP/capabilities.noqeri"

cat > "$TMP/capabilities_ok.noqeri" <<'EOF'
function fetch(): string uses Network {
    return Network.request("https://example.invalid")
}
EOF
"$NQ" check "$TMP/capabilities_ok.noqeri"

cat > "$TMP/dynamic_bounds.noqeri" <<'EOF'
function pick(index: usize): int {
    let values: [int; 3] = [4, 8, 12]
    return values[index]
}
EOF
"$NQ" nir "$TMP/dynamic_bounds.noqeri" -O0 > "$TMP/o0.nir"
"$NQ" nir "$TMP/dynamic_bounds.noqeri" -O3 > "$TMP/o3.nir"
grep -q 'check_bounds' "$TMP/o0.nir"
grep -q 'check_bounds' "$TMP/o3.nir"

echo "safe default, secure ABI boundary, capability effects, and verified optimized bounds checks passed"
