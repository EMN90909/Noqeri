#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
BUILD_DIR="${NOQERI_NATIVE_BUILD_DIR:-$ROOT/build-selfhost-native}"
COMPILER="${NOQERI_SELFHOST_BIN:-$BUILD_DIR/noqeri-stage4-native}"

if [ ! -x "$COMPILER" ]; then
  echo "Native self-host compiler not found; building Stage 2..4 first." >&2
  BUILD_DIR="$BUILD_DIR" bash "$ROOT/scripts/bootstrap-native.sh"
fi
exec "$COMPILER" "$@"
