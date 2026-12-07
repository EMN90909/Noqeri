#!/usr/bin/env python3
"""Fail-closed release evidence, byte comparison and malware scanning."""
import hashlib
import importlib.util
import json
import os
import pathlib
import platform
import re
import subprocess
import sys
import tempfile

P = pathlib.Path
def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()

def inventory(root, binary_only=False):
    result = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise RuntimeError(f"Unexpected symlink: {path}")
        if path.is_file():
            rel = path.relative_to(root).as_posix()
            if not binary_only or rel.startswith(("bin/", "lib/", "lib64/")):
                result[rel] = digest(path)
    if not result:
        raise RuntimeError(f"Empty inventory: {root}")
    return result

def output(command):
    try:
        return subprocess.check_output(command, stderr=subprocess.STDOUT, text=True, timeout=120).strip()
    except (OSError, subprocess.SubprocessError):
        return None

def compare(first, second, report, target, cache):
    a = inventory(first, True)
    b = inventory(second, True) if second is not None else None
    names = ["noqeri", "noqeri-nqri", "noqeri-web", "noqeri-pkg"]
    for name in names:
        if f"bin/{name}" not in a and f"bin/{name}.exe" not in a:
            raise RuntimeError(f"Required compiler component missing: {name}")
    # Capture dependency paths and selected configuration, not arbitrary cache
    # values that could contain credentials.
    config = {}
    for line in cache.read_text(encoding="utf-8").splitlines():
        if re.match(r"^(CMAKE_(C|CXX)_COMPILER|CMAKE_(C|CXX)_FLAGS|CMAKE_(EXE|SHARED)_LINKER_FLAGS|CMAKE_GENERATOR|NOQERI_|CURL_|OPENSSL_|OpenCL_|SQLite3_|PostgreSQL_|SDL2_)[A-Za-z0-9_]*:[^=]+=", line):
            k, v = line.split("=", 1)
            if not re.search(r"KEY|TOKEN|PASSWORD|SECRET", k, re.I):
                config[k] = v
    commands = {
        "cmake": ["cmake", "--version"],
        "git": ["git", "rev-parse", "HEAD"],
        "linux_packages": ["dpkg-query", "-W", "-f", "${Package}\t${Version}\n"],
        "macos_packages": ["brew", "list", "--versions"],
        "macos_sdk": ["xcodebuild", "-version"],
    }
    if platform.system() == "Windows":
        commands["visual_studio"] = [r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe", "-all", "-format", "json"]
    tools = {k: output(v) for k, v in commands.items()}
    mismatches = sorted(k for k in a.keys() | b.keys() if a.get(k) != b.get(k)) if b is not None else []
    report.write_text(json.dumps({"schema": 1, "target": target, "source_commit": tools["git"] or os.environ.get("GITHUB_SHA"),
        "runner": platform.platform(), "runner_image": os.environ.get("ImageVersion"),
        "run_id": os.environ.get("GITHUB_RUN_ID"), "run_attempt": os.environ.get("GITHUB_RUN_ATTEMPT"),
        "role": os.environ.get("NOQERI_REBUILD_ROLE"),
        "method": "clean rebuild on same runner and toolchain; unsigned installed bin/lib files" if b is not None else "independent runner; unsigned installed bin/lib files",
        "byte_identical": not mismatches if b is not None else None, "mismatches": mismatches, "sha256_first": a,
        "sha256_second": b, "configuration": config, "build_environment": tools}, indent=2) + "\n", encoding="utf-8")
    if mismatches:
        raise RuntimeError("Non-reproducible installed binaries: " + ", ".join(mismatches))

DESKTOP_TARGETS = ("linux-x86", "linux-x86_64", "linux-aarch64", "windows-x86", "windows-x86_64",
                   "windows-aarch64", "macos-x86_64", "macos-aarch64")

ALL_TARGETS = DESKTOP_TARGETS + ("android-armv7", "android-aarch64", "android-x86", "android-x86_64",
                               "freebsd-x86_64", "freebsd-aarch64", "openbsd-x86_64", "openbsd-aarch64")

def load_report(path):
    return json.loads(path.read_text(encoding="utf-8"))

def verify_identity(report, target):
    if (report.get("target") != target or report.get("source_commit") != os.environ.get("GITHUB_SHA")
        or report.get("run_id") != os.environ.get("GITHUB_RUN_ID")
        or report.get("run_attempt") != os.environ.get("GITHUB_RUN_ATTEMPT")):
        raise RuntimeError(f"Stale or mismatched evidence: {target}")

def verify_independent(root, targets=ALL_TARGETS):
    results = []
    for target in targets:
        primary = load_report(root / f"noqeri-build-evidence-{target}.json")
        second = load_report(root / f"noqeri-independent-evidence-{target}.json")
        for report in (primary, second):
            verify_identity(report, target)
        if primary.get("role") != "primary" or second.get("role") != "independent":
            raise RuntimeError(f"Invalid rebuild roles: {target}")
        hashes = primary.get("sha256_first")
        if (not hashes or primary.get("byte_identical") is not True
            or hashes != primary.get("sha256_second") or hashes != second.get("sha256_first")
            or second.get("sha256_second") is not None):
            raise RuntimeError(f"Independent raw byte comparison failed: {target}")
        for role in ("primary", "independent"):
            deps = load_report(root / f"noqeri-native-dependencies-{target}-{role}.json")
            verify_identity(deps, target)
            if deps.get("role") != role or not deps.get("installed") or not deps.get("cmake_link_targets"):
                raise RuntimeError(f"Missing native dependency evidence: {target}/{role}")
            if {k:v["sha256"] for k,v in deps["installed"].items()} != hashes:
                raise RuntimeError(f"Dependency inventory does not describe compared binaries: {target}/{role}")
        results.append({"target": target, "files": len(hashes), "byte_identical": True,
            "primary_runner_image": primary.get("runner_image"), "independent_runner_image": second.get("runner_image")})
    (root / "independent-rebuild-verification.json").write_text(json.dumps({
        "source_commit": os.environ.get("GITHUB_SHA"), "targets": results}, indent=2)+"\n", encoding="utf-8")

def seal(stage, report, target):
    report.write_text(json.dumps({"target":target,"source_commit":os.environ.get("GITHUB_SHA"),
        "run_id":os.environ.get("GITHUB_RUN_ID"),"run_attempt":os.environ.get("GITHUB_RUN_ATTEMPT"),
        "files":inventory(stage)}, indent=2)+"\n", encoding="utf-8")

def scan(root):
    spec = importlib.util.spec_from_file_location("repackage", P(__file__).resolve().parents[1] / "distribution/repackage_release.py")
    repackage = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(repackage)
    scans = []
    evidence = []
    verify_independent(root)
    for target in repackage.TARGETS:
        if target in ALL_TARGETS:
            report = root / f"noqeri-build-evidence-{target}.json"
            item = json.loads(report.read_text(encoding="utf-8"))
            if item.get("target") != target or not item.get("byte_identical") or item.get("source_commit") != os.environ.get("GITHUB_SHA"):
                raise RuntimeError(f"Invalid rebuild evidence: {target}")
            evidence.append(target)
    # Scan the final distribution artifacts, including installers, without
    # executing them. Also explicitly extract the original SDK for each target.
    def clam(path):
        p = subprocess.run(["clamscan", "--recursive=yes", "--infected",
            "--max-filesize=1024M", "--max-scansize=1536M", "--alert-exceeds-max=yes", str(path)],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
        print(p.stdout, flush=True)
        scans.append({"path": path.name, "exit_code": p.returncode, "output": p.stdout})
        if p.returncode:
            raise RuntimeError(f"Malware scanner returned {p.returncode}: {path.name}")
    try:
        clam(root)
        for target in repackage.TARGETS:
            suffix = ".zip" if target.startswith("windows-") else ".tar.gz"
            candidates = sorted(root.glob(f"noqeri-stage-sdk-v*-{target}{suffix}")) or sorted(root.glob(f"noqeri-sdk-v*-{target}{suffix}"))
            if len(candidates) != 1:
                raise RuntimeError(f"Missing or ambiguous original SDK archive: {target}")
            with tempfile.TemporaryDirectory(prefix="noqeri-scan-") as tmp:
                stage, compiler = repackage.extract_sdk(candidates[0], target, P(tmp))
                if target in ALL_TARGETS:
                    sealed = load_report(root / f"noqeri-payload-evidence-{target}.json")
                    verify_identity(sealed, target)
                    if sealed.get("files") != inventory(stage):
                        raise RuntimeError(f"Archived SDK differs from sealed post-signing payload: {target}")
                clam(stage)
                # The repacked release archive has a different root; compare
                # every original staged file against every shipped format.
                if candidates[0].name.startswith("noqeri-stage-"):
                    import tarfile, zipfile
                    prefix=candidates[0].name.replace("noqeri-stage-","noqeri-",1)
                    prefix=prefix.removesuffix(".tar.gz").removesuffix(".zip")
                    formats=[root/(prefix+".zip")]
                    if not target.startswith("windows-"): formats.append(root/(prefix+".tar.gz"))
                    staged=inventory(stage)
                    for packed in formats:
                        seen={}
                        def add(name,stream):
                            if not name.startswith(prefix+"/"): raise RuntimeError("Wrong portable archive root")
                            rel=name[len(prefix)+1:]
                            if rel in seen: raise RuntimeError("Duplicate portable member")
                            seen[rel]=hashlib.file_digest(stream,"sha256").hexdigest()
                        if packed.suffix==".zip":
                            with zipfile.ZipFile(packed) as z:
                                for member in z.infolist():
                                    if not member.is_dir():
                                        with z.open(member) as stream: add(member.filename,stream)
                        else:
                            with tarfile.open(packed,"r:gz") as tar:
                                for member in tar:
                                    if not member.isfile(): raise RuntimeError("Unexpected portable archive member")
                                    with tar.extractfile(member) as stream: add(member.name,stream)
                        if any(seen.get(k)!=v for k,v in staged.items()) or set(seen)-set(staged)-{"README.txt","LICENSE","sdk-components.json"}:
                            raise RuntimeError("Portable archive does not preserve exact staged bytes: "+packed.name)
    finally:
        (root / "malware-scan.json").write_text(json.dumps({"engine": output(["clamscan", "--version"]),
            "native_reproducibility_targets": evidence, "results": scans}, indent=2) + "\n", encoding="utf-8")

def verify_android_signature(root):
    report=load_report(root/"noqeri-android-signing-evidence.json")
    expected=os.environ.get("ANDROID_SIGNER_SHA256","").replace(":","").lower()
    apks=list(root.glob("noqeri-*-android-universal-release.apk"))
    if (not re.fullmatch(r"[a-f0-9]{64}",expected) or len(apks)!=1
        or report.get("publisher")!="Noethric" or report.get("application_id")!="org.noqeri.mobile"
        or report.get("source_commit")!=os.environ.get("GITHUB_SHA")
        or report.get("certificate_sha256")!=expected
        or report.get("apk_sha256")!=digest(apks[0])
        or report.get("signature_schemes")!=["v2","v3"]
        or list(root.glob("noqeri-*-android-universal-unsigned.apk"))
        or list(root.glob("noqeri-*-android-universal-debug.apk"))):
        raise RuntimeError("Invalid Noethric Android signing evidence")

def main():
    mode = sys.argv[1]
    if mode == "compare":
        compare(P(sys.argv[2]), P(sys.argv[3]), P(sys.argv[4]), sys.argv[5], P(sys.argv[6]))
    elif mode == "record":
        compare(P(sys.argv[2]), None, P(sys.argv[3]), sys.argv[4], P(sys.argv[5]))
    elif mode == "independent":
        verify_independent(P(sys.argv[2]))
    elif mode == "seal":
        seal(P(sys.argv[2]), P(sys.argv[3]), sys.argv[4])
    elif mode == "android-signature":
        verify_android_signature(P(sys.argv[2]))
    elif mode == "scan":
        scan(P(sys.argv[2]))
    elif mode == "verify-download":
        if inventory(P(sys.argv[2])) != inventory(P(sys.argv[3])):
            raise RuntimeError("Downloaded release differs from signed local payload")
    else:
        raise SystemExit("Unknown release security command")
if __name__ == "__main__":
    main()
