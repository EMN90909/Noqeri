#!/usr/bin/env bash
set -euo pipefail
: "${APPLE_CERT_P12_BASE64:?Developer ID certificates required}"
: "${APPLE_CERT_PASSWORD:?certificate password required}"
: "${APPLE_SIGN_IDENTITY:?Developer ID Application identity required}"
: "${APPLE_INSTALL_IDENTITY:?Developer ID Installer identity required}"
: "${APPLE_NOTARY_KEY_BASE64:?notary API key required}"
: "${APPLE_NOTARY_KEY_ID:?notary key ID required}"
: "${APPLE_NOTARY_ISSUER:?notary issuer required}"
[[ "$APPLE_SIGN_IDENTITY" == "Developer ID Application:"* ]]
[[ "$APPLE_INSTALL_IDENTITY" == "Developer ID Installer:"* ]]
umask 077
work="$(mktemp -d)"
keychain="$work/sign.keychain-db"
cleanup(){ security delete-keychain "$keychain" >/dev/null 2>&1 || true; rm -rf "$work"; }
trap cleanup EXIT
password="$(openssl rand -hex 24)"
printf '%s' "$APPLE_CERT_P12_BASE64" | base64 -D > "$work/cert.p12"
printf '%s' "$APPLE_NOTARY_KEY_BASE64" | base64 -D > "$work/AuthKey.p8"
security create-keychain -p "$password" "$keychain"
security unlock-keychain -p "$password" "$keychain"
security import "$work/cert.p12" -k "$keychain" -P "$APPLE_CERT_PASSWORD" -T /usr/bin/codesign -T /usr/bin/productsign
security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$password" "$keychain" >/dev/null
notarize() {
  xcrun notarytool submit "$1" --key "$work/AuthKey.p8" --key-id "$APPLE_NOTARY_KEY_ID" --issuer "$APPLE_NOTARY_ISSUER" --wait --output-format json > "$work/result.json"
  python3 -c 'import json,sys; r=json.load(open(sys.argv[1])); print(r.get("id"),r.get("status")); assert r.get("status")=="Accepted"' "$work/result.json"
}
case "$1" in
  payload)
    found=0
    while IFS= read -r -d '' file; do
      if file -b "$file" | grep -q 'Mach-O'; then
        codesign --force --options runtime --timestamp --keychain "$keychain" --sign "$APPLE_SIGN_IDENTITY" "$file"
        codesign --verify --strict --verbose=2 "$file"
        found=$((found+1))
      fi
    done < <(find "$2/bin" "$2/lib" -type f -print0)
    test "$found" -ge 4
    ditto -c -k --keepParent "$2" "$work/sdk.zip"
    notarize "$work/sdk.zip"
    ;;
  installer)
    productsign --keychain "$keychain" --sign "$APPLE_INSTALL_IDENTITY" "$2" "$work/signed.pkg"
    notarize "$work/signed.pkg"
    xcrun stapler staple "$work/signed.pkg"
    xcrun stapler validate "$work/signed.pkg"
    pkgutil --check-signature "$work/signed.pkg"
    spctl --assess --type install --verbose=2 "$work/signed.pkg"
    mv "$work/signed.pkg" "$2"
    ;;
  *) exit 2;;
esac
