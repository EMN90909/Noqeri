#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
compiler="${NOQERI_WEB:-$root/build/noqeri-web}"
out="${1:-$root/dist/noqeri-site}"
case "$out" in /*) ;; *) out="$root/$out";; esac
"$compiler" build "$root/site/main.noqeri" "$out"
mkdir -p "$out/assets"
cp "$root/site/assets/noqeri-icon.svg" "$root/site/assets/noqeri-mark.png" "$out/assets/"
python3 - "$out/index.html" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
s = p.read_text(encoding="utf-8")
old = "<title>Noqeri native web</title>"
assert s.count(old) == 1, "unexpected native renderer title"
s = s.replace(old, '<title>Noqeri — Simple source. Direct capability.</title><meta name="description" content="Noqeri is a general-purpose programming language for readable code, native execution and web development."><link rel="icon" href="./assets/noqeri-icon.svg" type="image/svg+xml">', 1)
p.write_text(s, encoding="utf-8")
PY
test -s "$out/theme.css"
test -s "$out/index.html"
grep -q 'Direct capability.' "$out/index.html"
if grep -qi '<script' "$out/index.html"; then exit 1; fi
printf 'Native site built at %s\n' "$out"
