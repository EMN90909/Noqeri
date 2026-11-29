#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
NOQERI_PKG=${NOQERI_PKG:-"$ROOT/dist/sdk-stage/bin/noqeri-pkg"}
OUT=${NOQERI_NODULE_OUT:-"$ROOT/dist/nodules"}
mkdir -p "$OUT"

for package in "$ROOT"/Packages/*; do
  [ -f "$package/package.noqeri" ] || continue
  name=$(sed -n 's/.*name: "noqeri\/\([^"]*\)".*/\1/p' "$package/package.noqeri" | head -1)
  [ -n "$name" ] || name=$(basename "$package")
  version=$(sed -n 's/.*version: "\([^"]*\)".*/\1/p' "$package/package.noqeri" | head -1)
  "$NOQERI_PKG" pack "$package" "$OUT/noqeri-$name-$version.ndl"
done
printf 'built Nodules in %s\n' "$OUT"
