"""Exercise the server with independent library fixtures and isolated replay state."""
import contextlib
import importlib.util
import io
from pathlib import Path
import struct
from tempfile import NamedTemporaryFile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

server_path = Path(__file__).resolve().parents[2] / "app" / "server" / "server.py"
spec = importlib.util.spec_from_file_location("wearable_receiver", server_path)
server = importlib.util.module_from_spec(spec)
try:
    spec.loader.exec_module(server)
except ImportError as exc:
    raise unittest.SkipTest(f"server dependencies unavailable: {exc}") from exc


@unittest.skipUnless(server.HAVE_KEM and server.HAVE_DSA and server.HAVE_AEAD,
                     "complete host crypto dependencies required")
class AuthenticatedReportTest(unittest.TestCase):
    def test_accept_reject_and_restart(self):
        options = SimpleNamespace(transport_test=False, tamper="none", show_wire=False,
                                  dsa_mode="fips204", dsa_debug=False, replay=False,
                                  new_keys=False, reset_state=False)
        with NamedTemporaryFile(prefix="test-replay-", dir=Path.cwd(), delete=False) as state:
            state_file = Path(state.name)
        self.addCleanup(state_file.unlink, missing_ok=True)
        with patch.object(server, "STATE_FILE", str(state_file)):
            receiver = server.PQCServer(options)
            kem_pk, receiver._dk = server.ML_KEM_768.keygen()
            dsa_pk, dsa_sk = server.ML_DSA_65.keygen()
            receiver.watch_pk["watch"] = dsa_pk

            def make_packet(seq, valid_signature=True):
                header = struct.pack("<III", 42, seq, 1000)
                secret, ciphertext = server.ML_KEM_768.encaps(kem_pk)
                key, nonce = server.derive_aead(secret, 42, seq)
                sealed = server.ChaCha20Poly1305(key).encrypt(nonce, bytes(16), header)
                sig = server.ML_DSA_65.sign(dsa_sk, header + ciphertext + sealed)
                if not valid_signature:
                    sig = sig[:-1] + bytes([sig[-1] ^ 1])
                return header + struct.pack("<1088sH64sH3309sH?", ciphertext, len(ciphertext),
                                            sealed, len(sealed), sig, len(sig), True)

            first = make_packet(1)
            second = make_packet(2)
            with contextlib.redirect_stdout(io.StringIO()):
                receiver.process_packet("watch", first, 0)
                receiver.process_packet("watch", first, 0)
                receiver.process_packet("watch", make_packet(2, False), 0)
                with patch.object(server, "HAVE_DSA", False):
                    receiver.process_packet("watch", second, 0)
                receiver.process_packet("watch", second, 0)
            self.assertEqual((receiver.accepted, receiver.rejected), (2, 3))
            self.assertEqual(server.PQCServer(options).device_seq, {42: 2})
