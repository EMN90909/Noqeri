#!/usr/bin/env bash
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
NOQERI_PKG=${NOQERI_PKG:-"$ROOT/dist/sdk-stage/bin/noqeri-pkg"}
OUT=${NOQERI_STASH_OUT:-"$ROOT/dist/stashes"}
# External published releases are authoritative. Local packaging is explicit.
if [[ "${1:-}" != "--local" ]]; then
  exec python3 "$ROOT/scripts/release/stage-external-stashes.py" "$@"
fi
shift
[[ $# -eq 0 ]] || { echo "--local accepts no additional arguments" >&2; exit 2; }
mkdir -p "$OUT"

for package in "$ROOT"/Packages/*; do
  [ -f "$package/package.noqeri" ] || continue
  name=$(sed -n 's/.*name: "noqeri\/\([^"]*\)".*/\1/p' "$package/package.noqeri" | head -1)
  [ -n "$name" ] || name=$(basename "$package")
  version=$(sed -n 's/.*version: "\([^"]*\)".*/\1/p' "$package/package.noqeri" | head -1)
  "$NOQERI_PKG" pack "$package" "$OUT/noqeri-$name-$version.stash"
done
printf 'built Stashes in %s\n' "$OUT"
