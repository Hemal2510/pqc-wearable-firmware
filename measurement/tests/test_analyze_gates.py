import unittest

from analyze_gates import analyze, summarize


class GateAnalysisTest(unittest.TestCase):
    def test_overlap_and_incomplete(self):
        samples = [(0, 100, 0), (.001, 1000, 1), (.002, 2000, 3),
                   (.003, 3000, 2), (.004, 100, 0), (.005, 100, 1)]
        first, second, truncated = analyze(samples, 1000, 3, {"kem": 0, "radio": 1}, .25)
        self.assertTrue(first["valid"])
        self.assertEqual(first["overlaps"], ["radio"])
        self.assertEqual(second["overlaps"], ["kem"])
        self.assertFalse(truncated["valid"])
        self.assertAlmostEqual(first["gross_uj"], 9)
        self.assertAlmostEqual(first["incremental_uj"], 7.5)

    def test_percentile_and_single_sample(self):
        self.assertIsNone(summarize([9])["stdev"])
        self.assertAlmostEqual(summarize([1, 3, 5])["p95"], 4.8)


if __name__ == "__main__":
    unittest.main()
