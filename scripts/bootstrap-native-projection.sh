#!/usr/bin/env bash
# Derive the deliberately reduced, never-packaged x64-only compiler manifest
# for the immutable Stage-1/2 seed. All final compilers use the full manifest.
set -euo pipefail
test "$#" = 2
for module in native_arm64 c_emitter llvm_emitter; do
  test "$(grep -c "^Compiler/selfhost/${module}.noqeri$" "$1")" = 1
done
sed -e 's@^Compiler/selfhost/native_arm64.noqeri$@Compiler/selfhost/native_arm64_bootstrap.noqeri@' \
    -e 's@^Compiler/selfhost/c_emitter.noqeri$@Compiler/selfhost/c_emitter_bootstrap.noqeri@' \
    -e 's@^Compiler/selfhost/llvm_emitter.noqeri$@Compiler/selfhost/llvm_emitter_bootstrap.noqeri@' "$1" > "$2"
