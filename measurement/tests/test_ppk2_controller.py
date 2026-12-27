import io
import unittest
from unittest.mock import Mock, patch

from ppk2_controller import collect_bytes


class CaptureTests(unittest.TestCase):
    @patch("ppk2_controller.time.sleep")
    @patch("ppk2_controller.time.monotonic", side_effect=[0, 0, .001, .001, .002])
    def test_records_before_source_enable(self, clock, sleep):
        output = io.BytesIO()
        device = Mock()
        device.get_data.return_value = bytes(400)

        def check_power(state):
            self.assertEqual(state, "ON")
            self.assertEqual(len(output.getvalue()), 400)

        device.toggle_DUT_power.side_effect = check_power
        self.assertEqual(collect_bytes(device, output, .001, .001), (400, .001, 100))
        device.toggle_DUT_power.assert_called_once_with("ON")

    @patch("ppk2_controller.time.monotonic", side_effect=[0, 0, .001])
    def test_no_power_without_baseline(self, clock):
        device = Mock()
        device.get_data.return_value = b""
        with self.assertRaisesRegex(RuntimeError, "insufficient baseline"):
            collect_bytes(device, io.BytesIO(), .001, .001)
        device.toggle_DUT_power.assert_not_called()
