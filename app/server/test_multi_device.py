"""Real cryptography fixtures and mocked BLE lifecycle tests."""
import asyncio
import hashlib
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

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

    def report(self, device, sequence, signer=None):
        header = struct.pack("<III", device, sequence, 123)
        secret, ciphertext = server.ML_KEM_768.encaps(self.server.server_kyber_pk)
        key, nonce = server.derive_aead(secret, device, sequence)
        sample = bytes([0, 72, 0, 98, 0, 1, 2]) + bytes(9)
        encrypted = server.ChaCha20Poly1305(key).encrypt(nonce, sample, header)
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

    def test_missing_signature_library_requires_explicit_transport_mode(self):
        with patch.object(server, "HAVE_DSA", False):
            with self.assertRaisesRegex(RuntimeError, "Full security requires"):
                server.PQCServer(options())
            self.assertTrue(server.PQCServer(options(transport_test=True)).transport_test)


class MockedBleTests(unittest.IsolatedAsyncioTestCase):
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
