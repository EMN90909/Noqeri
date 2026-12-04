#!/usr/bin/env bash
set -euo pipefail
NQ="$1"
CC="$2"
ROOT="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
printf '\000\001\377\042' > "$TMP/asset\"name.bin"
: > "$TMP/empty.bin"
"$NQ" build-exe "$ROOT/examples/hello.noqeri" "$TMP/hello" --backend=c --dynamic --embed="$TMP/asset\"name.bin" --embed="$TMP/empty.bin"
"$TMP/hello" | grep -q 'Hello from noqeri'
nm "$TMP/hello" | grep -q 'nq_embedded_asset_lookup'
"$NQ" build "$ROOT/examples/hello.noqeri" "$TMP/assets.o" --backend=c --embed="$TMP/asset\"name.bin" --embed="$TMP/empty.bin"
cat > "$TMP/check.c" <<'EOF'
#include "noqeri/embedded_assets.h"
#include <string.h>
int main(void) {
    const unsigned char expected[]={0,1,255,34};
    const struct nq_embedded_asset_record *asset=nq_embedded_asset_lookup("asset\"name.bin");
    const struct nq_embedded_asset_record *empty=nq_embedded_asset_lookup("empty.bin");
    return !(asset && asset->size==sizeof(expected) && !memcmp(asset->data,expected,sizeof(expected)) &&
             empty && empty->size==0 && !nq_embedded_asset_lookup("missing") && !nq_embedded_asset_lookup(0));
}
EOF
"$CC" -std=c11 -I "$ROOT/Include" "$TMP/check.c" "$TMP/assets.o" -lm -Wl,--gc-sections -o "$TMP/check"
"$TMP/check"
mkdir "$TMP/duplicate"
cp "$TMP/empty.bin" "$TMP/duplicate/empty.bin"
if "$NQ" build-exe "$ROOT/examples/hello.noqeri" "$TMP/duplicate-test" --backend=c --dynamic --embed="$TMP/empty.bin" --embed="$TMP/duplicate/empty.bin"; then
  echo 'duplicate asset basename was accepted' >&2
  exit 1
fi
echo 'Loom asset lookup regression passed'
