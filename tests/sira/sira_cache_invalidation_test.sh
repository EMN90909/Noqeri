#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SIRA="${SIRA_BIN:-$ROOT/build-selfhost-native/sira}"
SIRA="$(cd "$(dirname "$SIRA")" && pwd)/$(basename "$SIRA")"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

cd "$TMP"
"$SIRA" new cache_proof --app >/dev/null
cd "$TMP/cache_proof"

cat > src/leaf.noqeri <<'EOF'
// @roc(caps=clock)
// @rev(mode=deterministic)
record LeafV1 {
    val: i32
}
export function leaf_val(): int { return 10 }
EOF

cat > src/mid.noqeri <<'EOF'
import "leaf.noqeri"
export function mid_val(): int { return leaf_val() + 5 }
EOF

cat > src/main.noqeri <<'EOF'
import "mid.noqeri"
export function main(): int { return mid_val() - 15 }
EOF

assert_compiled() {
    local out
    out="$("$SIRA" build --json "$@")"
    echo "$out" | grep -q '"cached":false' || { echo "FAIL: expected cache miss (cached:false), got: $out" >&2; exit 1; }
}

assert_cached() {
    local out
    out="$("$SIRA" build --json "$@")"
    echo "$out" | grep -q '"cached":true' || { echo "FAIL: expected cache hit (cached:true), got: $out" >&2; exit 1; }
}

echo "1. Cold build -> Warm cache hit"
assert_compiled
assert_cached

echo "2. Transitive leaf import body edit -> Cache invalidation"
cat > src/leaf.noqeri <<'EOF'
// @roc(caps=clock)
// @rev(mode=deterministic)
record LeafV1 {
    val: i32
}
export function leaf_val(): int { return 11 }
EOF
assert_compiled
assert_cached

echo "3. Transitive ROC/REV/LSE/TIB contract changes -> Cache invalidation"
sed -i 's/@roc(caps=clock)/@roc(caps=clock,network)/' src/leaf.noqeri
assert_compiled
sed -i 's/@rev(mode=deterministic)/@rev(mode=record)/' src/leaf.noqeri
assert_compiled
cat >> src/leaf.noqeri <<'EOF'
record LeafV2 {
    val: int
}
EOF
assert_compiled
cat >> src/leaf.noqeri <<'EOF'
// @tib(own=borrowed)
@abi("C") extern function strlen(s: *u8): usize
EOF
assert_compiled
assert_cached

echo "4. Configuration & manifest/lock changes -> Cache invalidation"
assert_compiled --release
assert_cached --release
assert_compiled --profile=shlite
assert_cached --profile=shlite
assert_compiled --unsafe
assert_cached --unsafe

"$SIRA" add noqeri-json 0.1.6 >/dev/null
assert_compiled
sed -i 's/0.1.0/0.1.1/' project.nqon
assert_compiled
assert_cached

echo "ALL SIRA CACHE INVALIDATION PROOFS PASSED."
