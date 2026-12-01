#!/usr/bin/env sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
NOQERI_BIN=${NOQERI_BIN:-"$ROOT/build/noqeri"}
OUT=${NOQERI_ECOSYSTEM_OUT:-"$ROOT/dist/ecosystem-single-binary"}
BACKEND=${NOQERI_BACKEND:-c}

if [ ! -x "$NOQERI_BIN" ]; then
  echo "Noqeri compiler not found: $NOQERI_BIN" >&2
  echo "Build the SDK first or set NOQERI_BIN=/path/to/noqeri." >&2
  exit 2
fi

mkdir -p "$(dirname -- "$OUT")"
"$NOQERI_BIN" check "$ROOT/examples/ecosystem_single_binary.noqeri"
"$NOQERI_BIN" build-exe "$ROOT/examples/ecosystem_single_binary.noqeri" "$OUT" --backend="$BACKEND" --static
"$OUT"
echo "single-binary ecosystem verification: OK"
