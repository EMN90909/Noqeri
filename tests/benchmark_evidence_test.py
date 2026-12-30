"""Regression: each measured sample, not just warmups/final sample, must match."""
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

path = Path(__file__).resolve().parents[1] / "benchmarks/suite/rebuild_and_benchmark.py"
spec = importlib.util.spec_from_file_location("bench", path)
bench = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bench)


class BenchmarkEvidence(unittest.TestCase):
    def test_intermediate_wrong_checksum_fails(self):
        with patch.object(bench, "run_measured", side_effect=[
            ("42 0.1", .11, 10), ("43 0.1", .11, 10), ("42 0.1", .11, 10)
        ]):
            with self.assertRaisesRegex(RuntimeError, "sample 1: 43 != 42"):
                bench.measure_exec({"label":"test","run_cmd":["fixture"],"warmups":1,"runs":2}, 42)

    def test_raw_samples_and_median(self):
        with patch.object(bench, "run_measured", side_effect=[
            ("42 0.9", 1.0, 30), ("42 0.1", .2, 10), ("42 0.3", .4, 20)
        ]):
            med, rss, checksum, samples = bench.measure_exec(
                {"label":"test","run_cmd":["fixture"],"warmups":1,"runs":2}, 42)
        self.assertAlmostEqual(med, .2)
        self.assertEqual((rss, checksum), (15, 42))
        self.assertEqual([x["warmup"] for x in samples], [True, False, False])
        self.assertEqual([x["wall_seconds"] for x in samples], [1., .2, .4])

    def test_empty_boot_allowed_but_unparseable_output_rejected(self):
        row = {"label":"boot","run_cmd":["fixture"],"warmups":0,"runs":1}
        with patch.object(bench, "run_measured", return_value=("", .02, 4)):
            self.assertEqual(bench.measure_exec(row, 0, use_wall=True)[2], 0)
        with patch.object(bench, "run_measured", return_value=("wrong", .02, 4)):
            with self.assertRaisesRegex(RuntimeError, "Checksum mismatch"):
                bench.measure_exec(row, 0, use_wall=True)

if __name__ == "__main__":
    unittest.main()
