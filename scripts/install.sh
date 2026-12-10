#!/usr/bin/env sh
set -eu
BUILD_DIR=${BUILD_DIR:-build}
PREFIX=${PREFIX:-}
JOBS=${NOQERI_BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || nproc 2>/dev/null || printf 4)}
GEN_ARGS=""
if command -v ninja >/dev/null 2>&1; then
  GEN_ARGS="-G Ninja"
fi
# shellcheck disable=SC2086
cmake -S . -B "$BUILD_DIR" $GEN_ARGS -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" --config Release --parallel "$JOBS"
if [ -n "$PREFIX" ]; then
  cmake --install "$BUILD_DIR" --config Release --prefix "$PREFIX"
else
  cmake --install "$BUILD_DIR" --config Release
fi
