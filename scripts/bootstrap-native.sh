#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${1:-$ROOT/build-selfhost-native}"
SEED="$ROOT/Compiler/selfhost/trusted-stage2-native"
PIN_FILE="$ROOT/Compiler/selfhost/trusted-stage2-native.sha256"
MANIFEST="$ROOT/Compiler/selfhost/native-codegen-sources.txt"
SHLITE_MANIFEST="$ROOT/Compiler/selfhost/shlite-sources.txt"

if [[ ! -x "$SEED" ]]; then
  echo "missing executable pure-Noqeri seed: $SEED" >&2
  exit 1
fi
if [[ ! -f "$PIN_FILE" ]]; then
  echo "missing seed pin file: $PIN_FILE" >&2
  exit 1
fi

EXPECTED_SEED_SHA="$(tr -d ' \t\r\n' < "$PIN_FILE")"
ACTUAL_SEED_SHA="$(sha256sum "$SEED" | awk '{print $1}')"
if [[ "$ACTUAL_SEED_SHA" != "$EXPECTED_SEED_SHA" ]]; then
  if [[ "${NOQERI_BOOTSTRAP_ALLOW_UNPINNED:-0}" == "1" ]]; then
    echo "warning: seed sha256 mismatch (expected $EXPECTED_SEED_SHA, got $ACTUAL_SEED_SHA), continuing due to NOQERI_BOOTSTRAP_ALLOW_UNPINNED=1" >&2
  else
    echo "seed sha256 mismatch: expected $EXPECTED_SEED_SHA, got $ACTUAL_SEED_SHA" >&2
    exit 1
  fi
fi

mkdir -p "$OUT_DIR"

STAGE2_BIN="$OUT_DIR/stage2-native"
STAGE3_BIN="$OUT_DIR/stage3-native"
STAGE4_BIN="$OUT_DIR/stage4-native"
STAGE5_BIN="$OUT_DIR/stage5-native"
CANONICAL_BIN="$OUT_DIR/noqeri-stage4-native"
SHLITE_BIN="$OUT_DIR/noqeri-shlite"
PROOF_TXT="$OUT_DIR/bootstrap-proof.txt"
BOOTSTRAP_MANIFEST="$OUT_DIR/stage3-x64-sources.txt"

cp "$SEED" "$STAGE2_BIN"
chmod +x "$STAGE2_BIN"

echo "[1/5] Verifying Stage-2 pure-Noqeri seed ($ACTUAL_SEED_SHA)"
"$STAGE2_BIN" --version >/dev/null
"$STAGE2_BIN" --selftest

echo "[2/5] Stage 2 -> Stage 3 (capacity-limited x64-only pure-Noqeri compiler)"
# The immutable seed has a fixed NIR workspace. Build an explicitly limited
# x64 bootstrap compiler with the enlarged workspace, then rebuild the complete
# source. The intermediate is never a packaged compiler.
test "$(grep -c '^Compiler/selfhost/native_arm64.noqeri$' "$MANIFEST")" = 1
sed 's@^Compiler/selfhost/native_arm64.noqeri$@Compiler/selfhost/native_arm64_bootstrap.noqeri@' "$MANIFEST" > "$BOOTSTRAP_MANIFEST"
"$STAGE2_BIN" compile-manifest-exe --unsafe "$ROOT" "$BOOTSTRAP_MANIFEST" "$STAGE3_BIN"
"$STAGE3_BIN" --version >/dev/null
"$STAGE3_BIN" --selftest
printf 'function main(): int { return 42 }\n' > "$OUT_DIR/stage3-reject-arm64.noqeri"
rm -f "$OUT_DIR/stage3-reject-arm64.o"
if "$STAGE3_BIN" compile-arm64 "$OUT_DIR/stage3-reject-arm64.noqeri" "$OUT_DIR/stage3-reject-arm64.o"; then
  echo "Stage-3 x64-only intermediate incorrectly accepted an ARM64 artifact" >&2
  exit 1
fi
test ! -e "$OUT_DIR/stage3-reject-arm64.o"

echo "[3/5] Stage 3 -> Stage 4 & SHLite (pure-Noqeri ET_EXEC, zero C/C++/libc)"
"$STAGE3_BIN" compile-manifest-exe --unsafe --trusted-bootstrap "$ROOT" "$MANIFEST" "$STAGE4_BIN"
"$STAGE3_BIN" compile-manifest-exe --unsafe --trusted-bootstrap "$ROOT" "$SHLITE_MANIFEST" "$SHLITE_BIN"
cp "$STAGE4_BIN" "$CANONICAL_BIN"
chmod +x "$CANONICAL_BIN" "$SHLITE_BIN"

"$CANONICAL_BIN" --version >/dev/null
"$CANONICAL_BIN" --selftest
"$SHLITE_BIN" --version >/dev/null
"$SHLITE_BIN" --selftest

echo "[4/5] Stage 4 -> Stage 5 (bit-for-bit fixpoint check)"
"$CANONICAL_BIN" compile-manifest-exe --unsafe --trusted-bootstrap "$ROOT" "$MANIFEST" "$STAGE5_BIN"

if ! cmp -s "$STAGE4_BIN" "$STAGE5_BIN"; then
  echo "Stage 4 and Stage 5 native executables differ!" >&2
  sha256sum "$STAGE4_BIN" "$STAGE5_BIN" >&2
  exit 1
fi

STAGE4_SHA="$(sha256sum "$STAGE4_BIN" | awk '{print $1}')"
STAGE5_SHA="$(sha256sum "$STAGE5_BIN" | awk '{print $1}')"
SHLITE_SHA="$(sha256sum "$SHLITE_BIN" | awk '{print $1}')"

echo "[5/5] Verifying zero-GC symbols and smoke tests"
bash "$ROOT/scripts/verify_no_gc_symbols.sh" "$CANONICAL_BIN" "$SHLITE_BIN"

SMOKE_SRC="$OUT_DIR/bootstrap_smoke.noqeri"
SMOKE_EXE="$OUT_DIR/bootstrap_smoke"
SMOKE_SHLITE="$OUT_DIR/bootstrap_smoke_shlite"
printf 'function main(): int { return 42 }\n' > "$SMOKE_SRC"
"$CANONICAL_BIN" build-exe "$SMOKE_SRC" "$SMOKE_EXE"
set +e
"$SMOKE_EXE"
SMOKE_RC=$?
set -e
if [[ "$SMOKE_RC" -ne 42 ]]; then
  echo "Stage 4 build-exe smoke failed: expected exit 42, got $SMOKE_RC" >&2
  exit 1
fi

"$SHLITE_BIN" build-exe "$SMOKE_SRC" "$SMOKE_SHLITE"
set +e
"$SMOKE_SHLITE"
SHLITE_SMOKE_RC=$?
set -e
if [[ "$SHLITE_SMOKE_RC" -ne 42 ]]; then
  echo "SHLite build-exe smoke failed: expected exit 42, got $SHLITE_SMOKE_RC" >&2
  exit 1
fi

"$CANONICAL_BIN" check --unsafe "$ROOT/Compiler/selfhost/main.noqeri"

cat > "$PROOF_TXT" <<EOF
mode=pure-noqeri-et-exec
c_compiler=none
cpp_compiler=none
libc=none
seed_sha256=$ACTUAL_SEED_SHA
stage3_profile=x64-bootstrap-only
stage3_manifest_sha256=$(sha256sum "$BOOTSTRAP_MANIFEST" | awk '{print $1}')
stage4_sha256=$STAGE4_SHA
stage5_sha256=$STAGE5_SHA
shlite_sha256=$SHLITE_SHA
stage4_bytes=$(wc -c < "$STAGE4_BIN")
shlite_bytes=$(wc -c < "$SHLITE_BIN")
EOF

echo "Native self-hosting qualification and reproducibility test PASSED (100% pure Noqeri, zero C/C++)."
echo "Proof: $PROOF_TXT"
