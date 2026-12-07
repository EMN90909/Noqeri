import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location("release_security",ROOT/"scripts/release/release_security.py")
security=importlib.util.module_from_spec(spec)
spec.loader.exec_module(security)

class ReleaseSecurity(unittest.TestCase):
    def test_inventory_detects_tampering_and_symlink(self):
        with tempfile.TemporaryDirectory() as d:
            a=Path(d)/"a"; b=Path(d)/"b"
            a.mkdir(); b.mkdir()
            (a/"payload").write_bytes(b"abc"); (b/"payload").write_bytes(b"abc")
            self.assertEqual(security.inventory(a),security.inventory(b))
            (b/"payload").write_bytes(b"abd")
            self.assertNotEqual(security.inventory(a),security.inventory(b))
            (a/"link").symlink_to(a/"payload")
            with self.assertRaises(RuntimeError): security.inventory(a)

    def test_compare_fails_when_native_bytes_differ(self):
        with tempfile.TemporaryDirectory() as d:
            r=Path(d); a=r/"a"; b=r/"b"
            for p in (a,b):
                (p/"bin").mkdir(parents=True)
                for name in ("noqeri","noqeri-nqri","noqeri-web","noqeri-pkg"):
                    (p/"bin"/name).write_bytes(b"native")
            cache=r/"CMakeCache.txt"; cache.write_text("CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/c++\n")
            report=r/"report.json"
            security.compare(a,b,report,"linux-x86_64",cache)
            self.assertTrue(json.loads(report.read_text())["byte_identical"])
            (b/"bin/noqeri").write_bytes(b"changed")
            with self.assertRaises(RuntimeError): security.compare(a,b,report,"linux-x86_64",cache)
            self.assertFalse(json.loads(report.read_text())["byte_identical"])

    def test_independent_evidence_rejects_changed_bytes_and_stale_runs(self):
        with tempfile.TemporaryDirectory() as d, patch.dict(os.environ,{"GITHUB_SHA":"test-sha","GITHUB_RUN_ID":"1","GITHUB_RUN_ATTEMPT":"2"}):
            root=Path(d); target="linux-x86_64"; hashes={"bin/noqeri":"abc"}
            common={"target":target,"source_commit":"test-sha","run_id":"1","run_attempt":"2"}
            primary={**common,"role":"primary","sha256_first":hashes,"sha256_second":hashes,"byte_identical":True}
            second={**common,"role":"independent","sha256_first":hashes,"sha256_second":None}
            a=root/f"noqeri-build-evidence-{target}.json"; b=root/f"noqeri-independent-evidence-{target}.json"
            a.write_text(json.dumps(primary)); b.write_text(json.dumps(second))
            for role in ("primary","independent"):
                (root/f"noqeri-native-dependencies-{target}-{role}.json").write_text(json.dumps({**common,"role":role,"installed":{"bin/noqeri":{"sha256":"abc"}},"cmake_link_targets":[{"target":"noqeri"}]}))
            security.verify_independent(root,(target,))
            second["sha256_first"]={"bin/noqeri":"changed"}
            b.write_text(json.dumps(second))
            with self.assertRaises(RuntimeError): security.verify_independent(root,(target,))
            second["sha256_first"]=hashes; second["run_attempt"]="1"; b.write_text(json.dumps(second))
            with self.assertRaises(RuntimeError): security.verify_independent(root,(target,))

    def test_android_signing_evidence_rejects_tampering(self):
        with tempfile.TemporaryDirectory() as d, patch.dict(os.environ,{"GITHUB_SHA":"test-sha","ANDROID_SIGNER_SHA256":"a"*64}):
            root=Path(d); apk=root/"noqeri-0.1.5.6-android-universal-release.apk"
            apk.write_bytes(b"test")
            report={"publisher":"Noethric","application_id":"org.noqeri.mobile","certificate_sha256":"a"*64,
                    "apk_sha256":security.digest(apk),"source_commit":"test-sha","signature_schemes":["v2","v3"]}
            (root/"noqeri-android-signing-evidence.json").write_text(json.dumps(report))
            security.verify_android_signature(root)
            apk.write_bytes(b"changed")
            with self.assertRaises(RuntimeError): security.verify_android_signature(root)

    @unittest.skipUnless(shutil.which("gpg"),"GPG required")
    def test_sign_release_and_detect_tamper(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d); home=root/"keyring"; home.mkdir(mode=0o700)
            artifacts=root/"assets"; artifacts.mkdir()
            (artifacts/"sdk.bin").write_bytes(b"test artifact")
            env={**os.environ,"GNUPGHOME":str(home)}
            subprocess.run(["gpg","--batch","--pinentry-mode","loopback","--passphrase","","--quick-generate-key","Noqeri CI test <test@example.invalid>","ed25519","sign","1d"],env=env,check=True)
            keys=subprocess.check_output(["gpg","--batch","--with-colons","--fingerprint"],env=env,text=True)
            fpr=next(line.split(":")[9] for line in keys.splitlines() if line.startswith("fpr:"))
            key=subprocess.check_output(["gpg","--batch","--armor","--export-secret-keys",fpr],env=env,text=True)
            env.update(NOQERI_RELEASE_GPG_PRIVATE_KEY=key,NOQERI_RELEASE_GPG_FINGERPRINT=fpr,NOQERI_RELEASE_GPG_PASSPHRASE="")
            subprocess.run(["bash",str(ROOT/"scripts/release/sign-release.sh"),str(artifacts)],env=env,check=True)
            subprocess.run(["gpg","--batch","--verify",str(artifacts/"SHA256SUMS.asc"),str(artifacts/"SHA256SUMS")],env=env,check=True)
            subprocess.run(["sha256sum","-c","SHA256SUMS"],cwd=artifacts,check=True)
            verifier=["bash",str(ROOT/"scripts/release/verify-release.sh"),str(artifacts),fpr]
            subprocess.run(verifier,check=True)
            (artifacts/"unsigned.bin").write_bytes(b"not signed")
            self.assertNotEqual(subprocess.run(verifier).returncode,0)
            (artifacts/"unsigned.bin").unlink()
            self.assertNotEqual(subprocess.run(verifier[:-1]+["A"*40]).returncode,0)
            (artifacts/"sdk.bin").write_bytes(b"tampered")
            self.assertNotEqual(subprocess.run(["sha256sum","-c","SHA256SUMS"],cwd=artifacts).returncode,0)

if __name__=="__main__":
    unittest.main()
