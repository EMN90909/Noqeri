#!/usr/bin/env bash
# Verify every file and trust the fingerprint from an independent channel.
set -euo pipefail
[[ "$2" =~ ^[0-9A-F]{40}$|^[0-9A-F]{64}$ ]] || { echo "Full trusted fingerprint required" >&2; exit 2; }
trusted="$2"
export GNUPGHOME
GNUPGHOME="$(mktemp -d)"
chmod 700 "$GNUPGHOME"
trap 'rm -rf "$GNUPGHOME"' EXIT
cd "$1"
gpg --batch --import release-signing-public.asc
# Reject bundles that introduce unrelated trusted keys.
mapfile -t fingerprints < <(gpg --batch --with-colons --list-keys | awk -F: '$1=="pub"{primary=1;next} primary&&$1=="fpr"{print $10;primary=0}')
[[ "${#fingerprints[@]}" == 1 && "${fingerprints[0]}" == "$trusted" ]]
gpg --batch --status-fd 1 --verify SHA256SUMS.asc SHA256SUMS > "$GNUPGHOME/status"
awk -v trusted="$trusted" '$1=="[GNUPG:]" && $2=="VALIDSIG" && ($3==trusted || $NF==trusted){ok=1} END{exit !ok}' "$GNUPGHOME/status"
cmp SHA256SUMS checksums.txt
cmp SHA256SUMS.asc checksums.txt.asc
python3 - <<'PY'
from pathlib import Path
import re
root=Path(".")
expected=set()
for line in (root/"SHA256SUMS").read_text(encoding="ascii").splitlines():
    m=re.fullmatch(r"[0-9a-f]{64}  ([A-Za-z0-9][A-Za-z0-9._+-]*)",line)
    if not m or m[1] in expected:
        raise SystemExit("Invalid or duplicate checksum entry")
    expected.add(m[1])
    if not (root/m[1]).is_file() or (root/m[1]).is_symlink():
        raise SystemExit("Missing/unsafe signed asset: "+m[1])
actual=set()
for p in root.iterdir():
    if not p.is_file() or p.is_symlink():
        raise SystemExit("Unexpected release member")
    actual.add(p.name)
if actual!=expected|{"SHA256SUMS","SHA256SUMS.asc","checksums.txt","checksums.txt.asc"}:
    raise SystemExit("Unsigned or missing release asset")
PY
sha256sum --strict -c SHA256SUMS
