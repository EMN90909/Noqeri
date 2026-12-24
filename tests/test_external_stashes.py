import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import io
import json

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("stage_external", ROOT / "scripts/release/stage-external-stashes.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class Response(io.BytesIO):
    def geturl(self):
        return "https://example.test/archive.stash"

class ExternalStashesTests(unittest.TestCase):
    def setUp(self):
        self.data = b"fixture archive bytes"
        self.package = {"archive": "distribution/fixture.stash", "integrity": "sha256:" + hashlib.sha256(self.data).hexdigest()}

    def test_pinned_catalog(self):
        lock = json.loads(module.LOCK.read_text())
        self.assertEqual(len(lock["packages"]), 27)
        self.assertEqual(len(set(lock["suite"])), 13)
        self.assertEqual(len({p["name"] for p in lock["packages"]}), 27)
        self.assertTrue(set(lock["suite"]) <= {p["name"] for p in lock["packages"]})
        for package in lock["packages"]:
            module.archive_name(package)

    def test_cache_and_offline(self):
        with tempfile.TemporaryDirectory() as d, patch.object(module.urllib.request, "urlopen") as fetch:
            out = Path(d)
            with self.assertRaises(ValueError):
                module.stage(self.package, out, "https://example.test/", True)
            target = out / "fixture.stash"
            target.write_bytes(self.data)
            self.assertEqual(module.stage(self.package, out, "https://example.test/", True), target)
            fetch.assert_not_called()
            target.write_bytes(b"bad")
            with self.assertRaises(ValueError):
                module.stage(self.package, out, "https://example.test/", True)

    def test_download_and_integrity(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d)
            with patch.object(module.urllib.request, "urlopen", return_value=Response(b"bad")):
                with self.assertRaises(ValueError):
                    module.stage(self.package, out, "https://example.test/")
                self.assertFalse((out / "fixture.stash").exists())
            with patch.object(module.urllib.request, "urlopen", return_value=Response(self.data)):
                self.assertEqual(module.stage(self.package, out, "https://example.test/").read_bytes(), self.data)

    def test_bad_paths_and_bases(self):
        with self.assertRaises(ValueError):
            module.archive_name(dict(self.package, archive="distribution/../bad.stash"))
        for base in ["http://example.test", "https://user:password@example.test", "https://example.test/?secret=1"]:
            with self.assertRaises(ValueError):
                module.validated_base(base)

if __name__ == "__main__":
    unittest.main()
