import contextlib
import io
import json
from pathlib import Path
import sqlite3
import struct
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import server


class AuthenticatedReports(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.encapsulation_key, cls.decapsulation_key = server.ML_KEM_768.keygen()
        cls.verify_key, cls.signing_key = server.ML_DSA_65.keygen()

    def setUp(self):
        directory = self.enterContext(tempfile.TemporaryDirectory())
        self.legacy_state = Path(directory) / "state.json"
        self.enterContext(patch.object(server, "STATE_FILE", str(self.legacy_state)))
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))

    def new_server(self):
        args = SimpleNamespace(transport_test=False, tamper="none", show_wire=False,
                               dsa_mode="fips204", dsa_debug=False, replay=False,
                               new_keys=False, reset_state=False)
        instance = server.PQCServer(args)
        self.addCleanup(instance.replay_db.close)
        instance._dk = self.decapsulation_key
        instance.watch_pk["watch"] = self.verify_key
        return instance

    def packet(self, sequence, *, bad_tag=False, bad_signature=False):
        header = struct.pack("<III", 1, sequence, 123)
        secret, kem_ciphertext = server.ML_KEM_768.encaps(self.encapsulation_key)
        key, nonce = server.derive_aead(secret, 1, sequence)
        payload = server.ChaCha20Poly1305(key).encrypt(nonce, bytes(16), header)
        if bad_tag:
            payload = bytes([payload[0] ^ 1]) + payload[1:]
        signature = server.ML_DSA_65.sign(self.signing_key, header + kem_ciphertext + payload)
        if bad_signature:
            signature = bytes([signature[0] ^ 1]) + signature[1:]
        return header + struct.pack(
            f"<1088sH64sH{len(signature)}sH?", kem_ciphertext, len(kem_ciphertext),
            payload, len(payload), signature, len(signature), True,
        )

    def test_valid_report_commits_and_replay_is_rejected_after_restart(self):
        first = self.new_server()
        packet = self.packet(1)
        first.process_packet("watch", packet, 0)
        self.assertEqual(first.accepted, 1)
        first.replay_db.close()
        restarted = self.new_server()
        restarted.process_packet("watch", packet, 0)
        restarted.process_packet("watch", self.packet(2), 0)
        self.assertEqual((restarted.accepted, restarted.rejected), (1, 1))

    def test_signature_and_aead_must_both_pass(self):
        instance = self.new_server()
        instance.process_packet("watch", self.packet(4, bad_signature=True), 0)
        instance.process_packet("watch", self.packet(4, bad_tag=True), 0)
        with patch.object(server, "HAVE_DSA", False):
            instance.process_packet("watch", self.packet(4), 0)
            with self.assertRaises(RuntimeError):
                self.new_server()
        self.assertEqual((instance.accepted, instance.rejected), (0, 3))
        self.assertEqual(instance._last_sequence(1), 0)

    def test_failed_commit_never_counts_as_accepted(self):
        instance = self.new_server()
        with patch.object(instance, "_commit_sequence", side_effect=sqlite3.OperationalError):
            instance.process_packet("watch", self.packet(1), 0)
        self.assertEqual((instance.accepted, instance.rejected), (0, 1))
        self.assertEqual(instance._last_sequence(1), 0)

    def test_legacy_counters_are_migrated(self):
        self.legacy_state.write_text(json.dumps({"seq": {"1": 9}}), encoding="utf-8")
        instance = self.new_server()
        self.assertEqual(instance._last_sequence(1), 9)
        self.assertFalse(instance._commit_sequence(1, 8))
        self.assertTrue(instance._commit_sequence(1, 10))
        self.assertEqual(self.new_server()._last_sequence(1), 10)

    def test_corrupt_legacy_state_refuses_authenticated_startup(self):
        self.legacy_state.write_text("{", encoding="utf-8")
        with self.assertRaises(ValueError):
            self.new_server()
        self.legacy_state.write_text('{"seq":{"1":7}}', encoding="utf-8")
        self.assertEqual(self.new_server()._last_sequence(1), 7)


if __name__ == "__main__":
    unittest.main()
