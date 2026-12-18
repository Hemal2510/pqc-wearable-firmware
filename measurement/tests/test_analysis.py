import unittest

from energy_calculator import integrate
from statistical_analysis import summarize


class IntegrationTests(unittest.TestCase):
    def test_constant_current_gate(self):
        trace = [(0, 10, 0), (.001, 200, 1), (.002, 200, 1), (.003, 10, 0)]
        window, = integrate(trace, 1000, 0)
        result = window.metrics(3)
        self.assertTrue(window.valid)
        self.assertAlmostEqual(result["charge_uc"], .4)
        self.assertAlmostEqual(result["energy_uj"], 1.2)
        self.assertAlmostEqual(result["mean_power_uw"], 600)
        self.assertAlmostEqual(result["duration_s"], .002)
        self.assertEqual(result["peak_ua"], 200)

    def test_missing_samples_and_truncated_windows(self):
        for trace in (
            [(0, 10, 0), (.001, 10, 1), (.003, 10, 0)],
            [(0, 10, 1), (.001, 10, 0)],
            [(0, 10, 0), (.001, 10, 1)],
            [(0, 10, 0), (.002, 10, 1), (.003, 10, 0)],
        ):
            with self.subTest(trace=trace):
                window, = integrate(trace, 1000, 0)
                self.assertFalse(window.valid)

    def test_invalid_trace(self):
        for trace in ([(0, 10, 256)], [(0, 10, 0), (0, 10, 0)]):
            with self.subTest(trace=trace), self.assertRaises(ValueError):
                list(integrate(trace, 1000))

    def test_statistics(self):
        summary = summarize([1, 2, 3])
        self.assertEqual(summary["median"], 2)
        self.assertEqual(summary["sample_stdev"], 1)
        self.assertAlmostEqual(summary["p95"], 2.9)
