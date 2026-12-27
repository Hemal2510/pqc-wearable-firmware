import io
import json
import unittest

from system_experiment import summarize_server_events


class ServerEventTests(unittest.TestCase):
    def test_server_summary(self):
        events = io.StringIO(
            '{"status":"accepted","signature_verified":true,"received_monotonic_ns":'
            '1000000000,"decision_monotonic_ns":1100000000,"packet_bytes":200,"reassembly_s":0.5}\n'
            '{"status":"sequence_rejected","received_monotonic_ns":1200000000,'
            '"decision_monotonic_ns":1201000000,"packet_bytes":200,"reassembly_s":0.6}\n'
        )
        result = summarize_server_events(events)
        self.assertEqual(result["accepted_bytes"], 200)
        self.assertEqual(result["acceptance_fraction"], 0.5)
        self.assertEqual(result["accepted_server_validation_s"]["mean"], 0.1)
        self.assertEqual(result["accepted_reassembly_s"]["mean"], 0.5)

    def test_link_events_do_not_count_as_reports(self):
        events = [json.dumps({"kind": "link", "stage": "connected",
                              "address": "watch", "monotonic_ns": 20})]
        summary = summarize_server_events(events)
        self.assertEqual(summary["link_events"], {"connected": 1})
        self.assertEqual(summary["completed_reassemblies"], 0)
        self.assertIsNone(summary["acceptance_fraction"])

    def test_invalid_event(self):
        with self.assertRaisesRegex(ValueError, "line 1"):
            summarize_server_events(['{"status":"unknown"}'])
