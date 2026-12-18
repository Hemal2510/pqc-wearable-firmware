"""Real cryptography fixtures and mocked BLE lifecycle tests."""
import asyncio
import hashlib
import hmac
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
from urllib.request import urlopen

import server


def options(**overrides):
    return SimpleNamespace(**(dict(transport_test=False, tamper="none", show_wire=False,
                                  dsa_debug=False, replay=False, new_keys=False) | overrides))


class CryptoTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (server.HAVE_DSA and server.HAVE_AEAD and server.HAVE_KEM):
            raise RuntimeError("Install requirements.txt to run the real crypto tests")
        cls.server_keys = server.ML_KEM_768.keygen()
        cls.keys = {device: server.ML_DSA_65.keygen() for device in (101, 202, 303)}

    def setUp(self):
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.multiple(server, STATE_FILE=folder / "state.json",
                                         KEYS_FILE=folder / "server.json",
                                         ENROLLMENT_FILE=folder / "enrolled.json"))
        server.write_json_atomic(server.KEYS_FILE, dict(ek=self.server_keys[0].hex(),
                                                       dk=self.server_keys[1].hex()))
        server.write_json_atomic(server.STATE_FILE, {"seq": {}})
        for device in (101, 202):
            server.enroll_device(str(device), hashlib.sha256(self.keys[device][0]).hexdigest())
        self.server = self.new_server()

    def new_server(self):
        instance = server.PQCServer(options())
        instance.generate_server_keys()
        return instance

    def announce(self, address, device, key_device=None):
        key = self.keys[device if key_device is None else key_device][0]
        self.server.handle_message(address, b"DPK\0" + struct.pack("<I", device) + key, 0)

    def report(self, device, sequence, signer=None, bad_tag=False, request_id=0):
        header = struct.pack("<III", device, sequence, 123)
        secret, ciphertext = server.ML_KEM_768.encaps(self.server.server_kyber_pk)
        key, nonce = server.derive_aead(secret, device, sequence)
        sample = bytes([0, 72, 0, 98, 0, 1, 2]) + struct.pack("<I", request_id) + bytes(5)
        encrypted = server.ChaCha20Poly1305(key).encrypt(nonce, sample, header)
        if bad_tag:
            encrypted = encrypted[:-1] + bytes([encrypted[-1] ^ 1])
        signing_key = self.keys[device if signer is None else signer][1]
        signature = server.ML_DSA_65.sign(signing_key, header + ciphertext + encrypted)
        return header + struct.pack("<1088sH64sH3309sH?", ciphertext, len(ciphertext),
                                    encrypted, len(encrypted), signature, len(signature), True)

    def test_interleaved_reports_with_identical_sequence_numbers(self):
        self.announce("A", 101)
        self.announce("B", 202)
        callbacks = [self.server.notification_handler(address) for address in ("A", "B")]
        reports = [self.report(device, 1) for device in (101, 202)]
        payload = 241
        total = (len(reports[0]) + payload - 1) // payload
        for idx in range(total):
            for callback, report in zip(callbacks, reports):
                start = idx * payload
                callback(None, bytes([1, idx, total]) + report[start:start + payload])
        self.assertEqual(self.server.device_seq, {101: 1, 202: 1})
        self.assertEqual(self.server.devices[101]["sensor"]["heart_rate"], 72)
        self.assertEqual(self.server.devices[202]["sensor"]["spo2"], 98)

    def test_single_device_and_replay(self):
        self.announce("A", 101)
        report = self.report(101, 1)
        self.server.process_packet("A", report, 0)
        self.server.process_packet("A", report, 0)
        self.assertEqual((self.server.accepted, self.server.rejected), (1, 1))

    def test_restart_restores_replay_state_and_accepts_next_report(self):
        self.announce("A", 101)
        report = self.report(101, 1)
        self.server.process_packet("A", report, 0)
        self.server = self.new_server()
        self.announce("A", 101)
        self.server.process_packet("A", report, 0)
        self.server.process_packet("A", self.report(101, 2), 0)
        self.assertEqual(self.server.device_seq, {101: 2})
        self.assertEqual((self.server.accepted, self.server.rejected), (1, 1))

    def test_tampered_ciphertext(self):
        self.announce("A", 101)
        report = bytearray(self.report(101, 1))
        report[server.OFF_CT + 1] ^= 1
        self.server.process_packet("A", bytes(report), 0)
        self.assertEqual((self.server.accepted, self.server.rejected), (0, 1))
        self.assertEqual(self.server.device_seq, {})

    def test_invalid_signature_does_not_affect_other_device(self):
        self.announce("A", 101)
        self.announce("B", 202)
        report = bytearray(self.report(101, 1))
        report[server.OFF_SIG] ^= 1
        self.server.process_packet("A", bytes(report), 0)
        self.server.process_packet("B", self.report(202, 1), 0)
        self.assertEqual(self.server.device_seq, {202: 1})

    def test_unregistered_device(self):
        self.announce("C", 303)
        self.server.process_packet("C", self.report(303, 1), 0)
        self.assertEqual(self.server.accepted, 0)
        self.assertNotIn("C", self.server.watch_identity)

    def test_mismatched_enrollment_key(self):
        self.announce("C", 101, key_device=303)
        self.server.process_packet("C", self.report(101, 1, signer=303), 0)
        self.assertEqual(self.server.accepted, 0)
        self.assertNotIn("C", self.server.watch_identity)

    def test_copying_public_key_does_not_prove_identity(self):
        self.announce("C", 101)
        self.server.process_packet("C", self.report(101, 1, signer=303), 0)
        self.assertNotIn("C", self.server.verified_links)
        self.assertEqual(self.server.accepted, 0)

    def test_signed_report_cannot_switch_device_id_on_a_link(self):
        self.announce("A", 101)
        self.server.process_packet("A", self.report(202, 1, signer=101), 0)
        self.assertEqual(self.server.device_seq, {})
        self.assertNotIn("A", self.server.verified_links)

    def test_scheduled_reading_requires_matching_authenticated_reply(self):
        self.server.scheduled = True
        self.announce("A", 101)
        self.announce("B", 202)

        async def check():
            result = asyncio.get_running_loop().create_future()
            self.server.pending_report = ("A", 101, 77, result)
            self.server.process_packet("B", self.report(202, 1, request_id=77), 0)
            self.server.process_packet("A", self.report(101, 1, request_id=76), 0)
            self.server.process_packet("A", self.report(101, 1, bad_tag=True, request_id=77), 0)
            self.assertFalse(result.done())
            self.assertEqual(self.server.device_seq, {})
            self.server.process_packet("A", self.report(101, 1, request_id=77), 0)
            self.assertTrue(result.result())
            self.assertEqual(self.server.device_seq, {101: 1})

        asyncio.run(check())

    def test_scheduled_status_cannot_replace_an_authenticated_reading(self):
        self.server.scheduled = True
        self.announce("A", 101)
        self.announce("B", 202)

        async def check():
            result = asyncio.get_running_loop().create_future()
            self.server.pending_report = ("A", 101, 77, result)
            self.server.handle_message("B", struct.pack("<4sIB", b"RSTS", 77, 1), 0)
            self.server.handle_message("A", struct.pack("<4sIB", b"RSTS", 76, 1), 0)
            self.assertFalse(result.done())
            self.server.handle_message("A", struct.pack("<4sIB", b"RSTS", 77, 1), 0)
            self.assertEqual(result.result(), "Watch reports no valid sensor sample")
            self.assertEqual(self.server.accepted, 0)
            self.assertEqual(self.server.device_seq, {})
            self.assertNotIn("A", self.server.verified_links)

        asyncio.run(check())

    def test_dashboard_separates_ble_links_from_authenticated_readings(self):
        self.server.watches = {address: SimpleNamespace(is_connected=True)
                               for address in ("A", "B", "C")}
        self.announce("A", 101)
        self.announce("B", 202)
        self.announce("C", 303)
        self.server.process_packet("A", self.report(101, 1), 0)
        self.server.process_packet("B", self.report(202, 1, bad_tag=True), 0)
        snapshot = asyncio.run(self.server.dashboard_snapshot())
        self.assertEqual(snapshot["connections"], 3)
        self.assertEqual(snapshot["unidentified"][0]["address"], "C")
        a, b = snapshot["devices"]
        self.assertTrue(a["authenticated"])
        self.assertEqual(a["sensor"]["spo2"], 98)
        self.assertEqual(a["accepted"], 1)
        self.assertFalse(b["authenticated"])
        self.assertIsNone(b["sensor"])
        self.server.watches["A"].is_connected = False
        a = asyncio.run(self.server.dashboard_snapshot())["devices"][0]
        self.assertIsNone(a["address"])
        self.assertFalse(a["authenticated"])
        self.assertEqual(a["sensor"]["spo2"], 98)

    def test_dashboard_history_persists_only_accepted_readings(self):
        from dashboard import open_history

        path = server.STATE_FILE.with_name("readings.sqlite3")
        self.announce("A", 101)
        self.announce("B", 202)
        with open_history(path) as history:
            self.server.reading_history = history
            self.server.process_packet("A", self.report(101, 1, bad_tag=True), 0)
            self.server.process_packet("A", self.report(101, 2), 0)
            self.server.process_packet("B", self.report(202, 1), 0)
        restarted = self.new_server()
        with open_history(path) as history:
            restarted.reading_history = history
            a = asyncio.run(restarted.dashboard_history(101, 2**32))
            b = asyncio.run(restarted.dashboard_history(202, 2**32))
            self.assertEqual([row["sequence"] for row in a["readings"]], [2])
            self.assertEqual([row["sequence"] for row in b["readings"]], [1])
            self.assertEqual(asyncio.run(restarted.dashboard_history(303, 2**32))["readings"], [])

    def test_dashboard_history_pages_without_missing_or_repeating_readings(self):
        from dashboard import PAGE_SIZE, open_history

        with open_history(":memory:") as history:
            sample = {"heart_rate": 72, "spo2": 98, "raw_ir": 200}
            for seq in range(1, PAGE_SIZE + 2):
                history.record(101, seq, "2026-01-01T12:00:00", sample)
            newest = history.page(101, 2**32)
            older = history.page(101, newest["next_before"])
            rows = newest["readings"] + older["readings"]
            self.assertEqual([row["sequence"] for row in rows],
                             list(range(PAGE_SIZE + 1, 0, -1)))
            self.assertIsNone(older["next_before"])

    def test_enrollment_refuses_identifier_collision(self):
        fingerprint = hashlib.sha256(self.keys[303][0]).hexdigest()
        with self.assertRaises(ValueError):
            server.enroll_device("101", fingerprint)

    def test_replay_store_failure_rejects_report(self):
        self.announce("A", 101)
        with patch.object(server, "write_json_atomic", side_effect=OSError("disk failure")):
            self.server.process_packet("A", self.report(101, 1), 0)
        self.assertEqual(self.server.device_seq, {})
        self.assertEqual(self.server.accepted, 0)

    def test_corrupt_replay_store_refuses_startup(self):
        server.STATE_FILE.write_text("{", encoding="utf-8")
        with self.assertRaises(ValueError):
            self.new_server()

    def test_missing_replay_store_refuses_existing_server_identity(self):
        self.announce("A", 101)
        self.server.process_packet("A", self.report(101, 1), 0)
        server.STATE_FILE.unlink()
        with self.assertRaisesRegex(RuntimeError, "Replay state is missing"):
            self.new_server()

    def test_invalid_replay_store_shape_and_counters_refuse_startup(self):
        for state in ({}, [], {"seq": None}, {"seq": {"0101": 1}},
                      {"seq": {"101": True}}, {"seq": {"101": 2**32}}):
            with self.subTest(state=state):
                server.write_json_atomic(server.STATE_FILE, state)
                with self.assertRaises(ValueError):
                    self.new_server()

    def test_first_start_creates_replay_state_before_server_identity(self):
        server.KEYS_FILE.unlink()
        server.STATE_FILE.unlink()
        self.new_server()
        self.assertEqual(server.read_json(server.STATE_FILE), {"seq": {}})
        self.assertTrue(server.KEYS_FILE.is_file())
        self.assertEqual(self.new_server().device_seq, {})

    def test_replace_failure_preserves_last_committed_counter(self):
        self.announce("A", 101)
        self.server.process_packet("A", self.report(101, 1), 0)
        with patch.object(server, "replace_and_sync", side_effect=OSError("replace failed")):
            self.server.process_packet("A", self.report(101, 2), 0)
        self.assertEqual(self.server.device_seq, {101: 1})
        self.assertEqual(self.server.devices[101]["accepted"], 1)
        self.assertEqual(self.new_server().device_seq, {101: 1})

    def test_valid_signature_with_bad_aead_tag_does_not_publish(self):
        self.announce("A", 101)
        self.server.process_packet("A", self.report(101, 1, bad_tag=True), 0)
        self.assertEqual(self.server.accepted, 0)
        self.assertEqual(self.server.device_seq, {})
        self.assertEqual(server.read_json(server.STATE_FILE), {"seq": {}})
        self.assertIsNone(self.server.devices[101]["sensor"])
        self.assertNotIn("A", self.server.verified_links)
        self.server.process_packet("A", self.report(101, 1), 0)
        self.assertEqual(self.server.device_seq, {101: 1})

    def test_hkdf_wire_encoding_and_domain_separation(self):
        secret = bytes(range(32))
        device, seq = 0x01020304, 0x05060708
        prk = hmac.digest(b"PQCW-v1", secret, "sha256")
        info = b"pqcw-aead\x04\x03\x02\x01\x08\x07\x06\x05"
        first = hmac.digest(prk, info + b"\x01", "sha256")
        second = hmac.digest(prk, first + info + b"\x02", "sha256")
        expected = first, second[:12]
        self.assertEqual(server.derive_aead(secret, device, seq), expected)
        self.assertNotEqual(server.derive_aead(secret, device + 1, seq), expected)
        self.assertNotEqual(server.derive_aead(secret, device, seq + 1), expected)
        self.assertNotEqual(server.derive_aead(bytes(reversed(secret)), device, seq), expected)

    def test_discarded_link_cannot_resume_without_identity_announcement(self):
        self.announce("A", 101)
        self.server.process_packet("A", self.report(101, 1), 0)
        self.server.watch_identity.pop("A")
        next_report = self.report(101, 2)
        self.server.process_packet("A2", next_report, 0)
        self.assertEqual(self.server.device_seq, {101: 1})
        self.announce("A2", 101)
        self.server.process_packet("A2", next_report, 0)
        self.assertEqual(self.server.device_seq, {101: 2})

    def test_same_signing_seed_reconstructs_enrolled_identity(self):
        seed = bytes(range(32))
        original_public, _ = server.ML_DSA_65.key_derive(seed)
        self.keys = self.keys | {404: server.ML_DSA_65.key_derive(seed)}
        server.enroll_device("404", hashlib.sha256(original_public).hexdigest())
        self.server = self.new_server()
        self.announce("D", 404)
        self.server.process_packet("D", self.report(404, 1), 0)
        self.assertEqual(self.server.device_seq, {404: 1})

    def test_missing_signature_library_requires_explicit_transport_mode(self):
        with patch.object(server, "HAVE_DSA", False):
            with self.assertRaisesRegex(RuntimeError, "Full security requires"):
                server.PQCServer(options())
            self.assertTrue(server.PQCServer(options(transport_test=True)).transport_test)


class MockedBleTests(unittest.IsolatedAsyncioTestCase):
    async def test_scheduler_services_ten_links_despite_a_timeout(self):
        instance = server.PQCServer(options(transport_test=True, scheduled_reports=True))
        order = []
        finished = asyncio.Event()

        async def send(client, message, *, log_transfer):
            magic, token = struct.unpack("<4sI", message)
            self.assertEqual(magic, b"RPT1")
            self.assertNotEqual(token, 0)
            address, device, pending_token, result = instance.pending_report
            self.assertEqual((address, device, pending_token), (str(client.id), client.id, token))
            order.append(device)
            if device != 1:
                result.set_result(True)
            if len(order) == 10:
                finished.set()

        for device in range(1, 11):
            address = str(device)
            instance.watches[address] = SimpleNamespace(id=device, is_connected=True)
            instance.watch_identity[address] = (device, b"key")
            instance.key_sent.add(address)

        with patch.object(instance, "send_chunked", send), patch.object(
                server, "REPORT_TIMEOUT_SECONDS", 0.02):
            task = asyncio.create_task(instance.report_scheduler())
            try:
                await asyncio.wait_for(finished.wait(), timeout=2)
                self.assertEqual(order, list(range(1, 11)))
                self.assertEqual(instance.poll_status[1], "No report received in this turn")
                self.assertEqual(instance.poll_status[2], "Report accepted")
            finally:
                task.cancel()
                await asyncio.gather(task, return_exceptions=True)

    async def test_dashboard_http_serves_page_and_status(self):
        import json
        from dashboard import serve_dashboard

        async def snapshot():
            return {"connections": 2}

        async def history(device, before):
            return {"device": device, "before": before}

        def fetch(port, path):
            with urlopen(f"http://127.0.0.1:{port}{path}", timeout=3) as response:
                return response.read()

        with serve_dashboard(snapshot, port=0, history=history) as port:
            self.assertIn(b"PQC Wearable Monitor", await asyncio.to_thread(fetch, port, "/"))
            status = await asyncio.to_thread(fetch, port, "/api/status")
            self.assertEqual(json.loads(status), {"connections": 2})
            data = await asyncio.to_thread(fetch, port, "/api/history?device=101&before=28")
            self.assertEqual(json.loads(data), {"device": 101, "before": 28})

    async def test_concurrent_provisioning_keeps_fragment_ids_stable(self):
        class MockWriter:
            mtu_size = 247

            def __init__(self):
                self.frames = []

            async def write_gatt_char(self, uuid, frame, response):
                self.frames.append(frame)
                await asyncio.sleep(0)

        instance = server.PQCServer(options(transport_test=True))
        a, b = MockWriter(), MockWriter()
        key_a, key_b = bytes([1]) * 1184, bytes([2]) * 1184
        await asyncio.gather(instance.send_chunked(a, key_a), instance.send_chunked(b, key_b))
        for writer, expected in ((a, key_a), (b, key_b)):
            receiver = server.Reassembler()
            for frame in writer.frames:
                message = receiver.feed(frame)
            self.assertEqual(message, expected)

    async def test_disconnect_and_reconnect_are_per_link(self):
        clients = {}

        class MockClient:
            mtu_size = 247

            def __init__(self, device):
                self.is_connected = False
                self.ready = asyncio.Event()
                self.handler = None
                clients[device.address] = self

            async def connect(self):
                self.is_connected = True

            async def disconnect(self):
                self.is_connected = False

            async def start_notify(self, uuid, callback):
                self.handler = callback
                self.ready.set()

            async def write_gatt_char(self, uuid, frame, response):
                raise AssertionError("Transport diagnostics must never provision a board key")

        instance = server.PQCServer(options(transport_test=True))
        instance.generate_server_keys()
        tasks = []

        async def connect(address):
            task = asyncio.create_task(instance.connect_watch(SimpleNamespace(address=address), address))
            tasks.append(task)
            await asyncio.sleep(0)
            await asyncio.wait_for(clients[address].ready.wait(), timeout=2)
            return task

        with patch.object(server, "BleakClient", MockClient):
            try:
                first = await connect("A")
                second = await connect("B")
                old_buffer = instance.reasm["A"]
                clients["A"].is_connected = False
                await asyncio.wait_for(first, timeout=2)
                self.assertFalse(second.done())
                self.assertIn("B", instance.watches)
                await connect("A")
                self.assertIsNot(instance.reasm["A"], old_buffer)
                self.assertIsNot(instance.reasm["A"], instance.reasm["B"])
            finally:
                for task in tasks:
                    task.cancel()
                await asyncio.gather(*tasks, return_exceptions=True)
        self.assertFalse(instance.watches)


if __name__ == "__main__":
    unittest.main()
