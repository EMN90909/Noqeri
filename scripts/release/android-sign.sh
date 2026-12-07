#!/usr/bin/env bash
set -euo pipefail
: "${ANDROID_KEYSTORE_BASE64:?production keystore required}"
: "${ANDROID_KEYSTORE_PASSWORD:?keystore password required}"
: "${ANDROID_KEY_PASSWORD:?key password required}"
: "${ANDROID_KEY_ALIAS:?key alias required}"
: "${ANDROID_SIGNER_SHA256:?trusted certificate fingerprint required}"
umask 077
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
printf '%s' "$ANDROID_KEYSTORE_BASE64" | base64 -d > "$work/release.keystore"
unset ANDROID_KEYSTORE_BASE64
tools="$ANDROID_HOME/build-tools/35.0.0"
shopt -s nullglob
files=("$1"/noqeri-*-android-universal-unsigned.apk)
[[ "${#files[@]}" == 1 ]]
apk="${files[0]}"
mkdir -p "$2"
out="$2/$(basename "${apk%-unsigned.apk}")-release.apk"
"$tools/zipalign" -P 16 -f 4 "$apk" "$work/aligned.apk"
"$tools/apksigner" sign --ks "$work/release.keystore" --ks-key-alias "$ANDROID_KEY_ALIAS" --ks-pass env:ANDROID_KEYSTORE_PASSWORD --key-pass env:ANDROID_KEY_PASSWORD --v1-signing-enabled false --v2-signing-enabled true --v3-signing-enabled true --out "$out" "$work/aligned.apk"
unset ANDROID_KEYSTORE_PASSWORD ANDROID_KEY_PASSWORD
"$tools/apksigner" verify --verbose --print-certs "$out" > "$work/verify.txt"
expected="$(printf '%s' "$ANDROID_SIGNER_SHA256" | tr -d ':' | tr '[:upper:]' '[:lower:]')"
[[ "$expected" =~ ^[0-9a-f]{64}$ ]]
actual="$(sed -n 's/^Signer #1 certificate SHA-256 digest: //p' "$work/verify.txt")"
[[ "$actual" == "$expected" ]]
grep -F 'Verified using v2 scheme (APK Signature Scheme v2): true' "$work/verify.txt"
grep -F 'Verified using v3 scheme (APK Signature Scheme v3): true' "$work/verify.txt"
"$tools/zipalign" -c -P 16 4 "$out"
"$tools/aapt" dump badging "$out" > "$work/badging.txt"
grep -F "package: name='org.noqeri.mobile'" "$work/badging.txt"
for abi in armeabi-v7a arm64-v8a x86 x86_64; do
  unzip -Z1 "$out" | grep -Fx "lib/$abi/libnoqeri_android.so"
done
# Compare all application entries, not signing metadata, against the candidate.
python3 - "$apk" "$out" "$expected" "$2/noqeri-android-signing-evidence.json" <<'PY'
import hashlib,json,os,sys,zipfile
def entries(path):
    with zipfile.ZipFile(path) as z:
        names=[n for n in z.namelist() if not n.startswith("META-INF/") and not n.endswith("/")]
        if len(set(names))!=len(names): raise SystemExit("duplicate APK member")
        return {n:hashlib.sha256(z.read(n)).hexdigest() for n in names}
if entries(sys.argv[1])!=entries(sys.argv[2]): raise SystemExit("APK content changed during signing")
with open(sys.argv[2],"rb") as f: sha=hashlib.file_digest(f,"sha256").hexdigest()
with open(sys.argv[4],"w") as f: json.dump({"publisher":"Noethric","application_id":"org.noqeri.mobile","certificate_sha256":sys.argv[3],"apk_sha256":sha,"source_commit":os.environ["GITHUB_SHA"],"signature_schemes":["v2","v3"]},f,indent=2)
PY
