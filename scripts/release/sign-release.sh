#!/usr/bin/env bash
set -euo pipefail
: "${NOQERI_RELEASE_GPG_PRIVATE_KEY:?protected release signing key required}"
: "${NOQERI_RELEASE_GPG_FINGERPRINT:?independently verified signing fingerprint required}"
export GNUPGHOME
GNUPGHOME="$(mktemp -d)"
chmod 700 "$GNUPGHOME"
trap 'rm -rf "$GNUPGHOME"' EXIT
printf '%s\n' "$NOQERI_RELEASE_GPG_PRIVATE_KEY" | gpg --batch --import
unset NOQERI_RELEASE_GPG_PRIVATE_KEY
fingerprint="$(gpg --batch --with-colons --fingerprint "$NOQERI_RELEASE_GPG_FINGERPRINT" | awk -F: '$1=="fpr" {print $10; exit}')"
test "$fingerprint" = "$NOQERI_RELEASE_GPG_FINGERPRINT"
cd "$1"
# No paths that can be interpreted as options or ambiguous checksum records.
python3 - <<'PY'
from pathlib import Path
import re
for p in Path(".").iterdir():
    if p.is_symlink() or not p.is_file() or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*",p.name):
        raise SystemExit("Unsafe release asset name or type: "+repr(p.name))
PY
rm -f SHA256SUMS SHA256SUMS.asc checksums.txt checksums.txt.asc
gpg --batch --armor --export "$fingerprint" > release-signing-public.asc
# All payload files, reports and the public key are bound by the signature.
find . -maxdepth 1 -type f ! -name SHA256SUMS -printf '%f\0' | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS
test -s SHA256SUMS
printf '%s\n' "${NOQERI_RELEASE_GPG_PASSPHRASE:-}" | gpg --batch --yes --pinentry-mode loopback --passphrase-fd 0 --local-user "$fingerprint" --armor --detach-sign SHA256SUMS
unset NOQERI_RELEASE_GPG_PASSPHRASE
gpg --batch --verify SHA256SUMS.asc SHA256SUMS
sha256sum -c SHA256SUMS
cp SHA256SUMS checksums.txt
cp SHA256SUMS.asc checksums.txt.asc
