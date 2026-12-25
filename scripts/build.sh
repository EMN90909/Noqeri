#!/usr/bin/env sh
set -eu
ROOT="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
JOBS="${NOQERI_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || nproc 2>/dev/null || printf 4)}"
WITH_CPP_ORACLE="${NOQERI_WITH_CPP_ORACLE:-0}"

for arg in "$@"; do
  case "$arg" in
    --with-cpp-oracle) WITH_CPP_ORACLE=1 ;;
  esac
done

if [ "${NOQERI_BOOTSTRAP_MODEL:-native}" = "nqri" ] || [ "$WITH_CPP_ORACLE" = "1" ] || [ "${NOQERI_FORCE_BUILD:-0}" = "1" ]; then
  GEN_ARGS=""
  if command -v ninja >/dev/null 2>&1; then
    GEN_ARGS="-G Ninja"
  fi
  if [ ! -x "$BUILD_DIR/noqeri" ] && [ ! -f "$BUILD_DIR/noqeri.exe" ] || [ "${NOQERI_FORCE_BUILD:-0}" = "1" ]; then
    # shellcheck disable=SC2086
    cmake -S "$ROOT" -B "$BUILD_DIR" $GEN_ARGS -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING="${NOQERI_BUILD_TESTING:-OFF}"
    cmake --build "$BUILD_DIR" --config Release --target noqeri noqeri-nqri --parallel "$JOBS"
  fi
fi

# Selfhost NIR Stage-4 is the primary default compiler path.
# NQRI remains an explicit independently pinned reproducibility check (NOQERI_BOOTSTRAP_MODEL=nqri).
if [ "${NOQERI_BOOTSTRAP_MODEL:-native}" = "nqri" ]; then
  NOQERI_NQRI_RUNTIME="${NOQERI_NQRI_RUNTIME:-$BUILD_DIR/noqeri-nqri}" BUILD_DIR="$BUILD_DIR" sh "$ROOT/scripts/bootstrap-nqri.sh"
else
  BUILD_DIR="${NOQERI_NATIVE_BUILD_DIR:-$ROOT/build-selfhost-native}" bash "$ROOT/scripts/bootstrap-native.sh"
fi
