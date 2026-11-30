#!/usr/bin/env python3
"""Stage immutable, SHA-256-verified external Nodule archives; never execute them."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "Packages" / "external-nodules.lock.json"
MAX_BYTES = 8 * 1024 * 1024

def validated_base(value):
    parsed = urllib.parse.urlsplit(value)
    if parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password or parsed.query or parsed.fragment:
        raise ValueError("archive base must be an HTTPS URL without credentials, query or fragment")
    return value.rstrip("/") + "/"

def archive_name(package):
    path = package["archive"]
    if not re.fullmatch(r"distribution/[A-Za-z0-9][A-Za-z0-9._-]*\.ndl", path):
        raise ValueError("invalid archive path: " + path)
    if not re.fullmatch(r"sha256:[0-9a-f]{64}", package["integrity"]):
        raise ValueError("invalid archive integrity")
    return path.split("/")[1]

def verified(data, package):
    return len(data) <= MAX_BYTES and "sha256:" + hashlib.sha256(data).hexdigest() == package["integrity"]

def stage(package, out, base, offline=False):
    target = out / archive_name(package)
    if target.is_file() and target.stat().st_size <= MAX_BYTES and verified(target.read_bytes(), package):
        return target
    if offline:
        raise ValueError("offline: missing or corrupt archive " + target.name)
    url = base + package["archive"]
    request = urllib.request.Request(url, headers={"User-Agent": "noqeri-nodules-suite/1"})
    with urllib.request.urlopen(request, timeout=60) as response:
        if urllib.parse.urlsplit(response.geturl()).scheme != "https":
            raise ValueError("archive redirected outside HTTPS")
        data = response.read(MAX_BYTES + 1)
    if not verified(data, package):
        raise ValueError("archive SHA-256 mismatch or size limit exceeded: " + target.name)
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=out, prefix=".nodule-", delete=False) as f:
        temporary = Path(f.name)
        try:
            f.write(data)
            f.close()
            os.replace(temporary, target)
        finally:
            temporary.unlink(missing_ok=True)
    return target

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all", action="store_true", help="stage all pinned public packages")
    parser.add_argument("--offline", action="store_true", help="verify existing local archives without networking")
    parser.add_argument("--out", type=Path, default=Path(os.environ.get("NOQERI_NODULE_OUT", str(ROOT / "dist/nodules"))))
    args = parser.parse_args()
    lock = json.loads(LOCK.read_text(encoding="utf-8"))
    base = validated_base(os.environ.get("NOQERI_NODULE_ARCHIVE_BASE", lock["archiveBase"]))
    names = set(lock["suite"])
    packages = [p for p in lock["packages"] if args.all or p["name"] in names]
    if not args.all and {p["name"] for p in packages} != names:
        raise ValueError("external Nodule suite lock is incomplete")
    for package in packages:
        target = stage(package, args.out, base, args.offline or os.environ.get("NOQERI_OFFLINE") == "1")
        print("verified", package["name"] + "@" + package["version"], target)

if __name__ == "__main__":
    main()
