#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"

export ZIG_BIN="${ZIG_BIN:-/home/antigravity/tools/zig}"
export NOQERI_BIN="${NOQERI_BIN:-${ROOT_DIR}/build/noqeri}"
export CLANG_BIN="${CLANG_BIN:-clang}"

echo "================================================================================"
echo "       NOQERI MULTI-LANGUAGE BENCHMARK SUITE (TIME + RAM + COMPILE TIME)"
echo "================================================================================"

echo "--- Compiler Versions ---"
echo "GCC:    $(gcc --version | head -n 1)"
echo "G++:    $(g++ --version | head -n 1)"
echo "Clang:  $($CLANG_BIN --version | head -n 1)"
echo "Rustc:  $(rustc --version)"
echo "Zig:    $($ZIG_BIN version)"
echo "Go:     $(go version)"
echo "Node:   $(node --version)"
echo "Noqeri: $($NOQERI_BIN --version | head -n 1)"
echo ""

cd "${SCRIPT_DIR}"
python3 "${SCRIPT_DIR}/rebuild_and_benchmark.py" --json "${SCRIPT_DIR}/benchmark-report.json"

echo ""
echo "--- SHA-256 Checksums of Built Executables ---"
sha256sum c_* cpp_* rust_* zig_modulo zig_matrix zig_sorting zig_image go_* noqeri_*_llvm noqeri_*_c
