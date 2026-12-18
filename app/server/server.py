#!/usr/bin/env python3
"""
PQC Wearable Health Monitor — Laptop Server

  ML-KEM-768        : key encapsulation (fresh shared secret per packet)
  HKDF-SHA256       : shared secret -> AEAD key + nonce
  ChaCha20-Poly1305 : authenticated encryption of the sensor reading
  ML-DSA-65         : signature over header | KEM ciphertext | encrypted data
  The server's ML-KEM keypair is stored in server_keys.json so the watch can pin it
  (trust on first use).  KEEP THAT FILE PRIVATE: it contains the private key.

Install:  py -3.12 -m pip install bleak kyber-py cryptography dilithium-py
Run:      py -3.12 server.py
Options:  --new-keys                 generate a fresh server keypair (watch must be re-paired)
          --tamper hdr|ct|data|sig   flip one bit of every packet (demo)
          --show-wire                print the crypto internals
          --enroll DEVICE_ID SHA256  enroll using the fingerprint from trusted board UART
          --replay                   resend the first accepted packet once (replay demo)
          --dsa-debug                when a signature fails, try alternative conventions
          --transport-test           BLE pipe test only
"""

import argparse
import asyncio
import hashlib
import json
import logging
import os
import secrets
import struct
import tempfile
from sqlite3 import Error as SqliteError
import time
import zlib
from datetime import datetime
from typing import Dict, Optional

from bleak import BleakClient, BleakScanner

try:
    from kyber_py.ml_kem import ML_KEM_768
    HAVE_KEM = True
except Exception:
    HAVE_KEM = False

try:
    from dilithium_py.ml_dsa import ML_DSA_65
    HAVE_DSA = True
except Exception:
    HAVE_DSA = False

try:
    from cryptography.exceptions import InvalidTag
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
    from cryptography.hazmat.primitives.kdf.hkdf import HKDF
    HAVE_AEAD = True
except Exception:
    HAVE_AEAD = False

logging.basicConfig(level=logging.INFO,
                    format='%(asctime)s [%(levelname)s] %(message)s',
                    datefmt='%H:%M:%S')
log = logging.getLogger("pqc_server")

# ─── BLE ──────────────────────────────────────────────────────
DEVICE_NAME  = "PQC_Wearable"
SERVICE_UUID = "12345678-1234-5678-1234-56789abcdef0"
TX_CHAR_UUID = "12345679-1234-5678-1234-56789abcdef0"   # watch -> laptop (notify)
RX_CHAR_UUID = "1234567a-1234-5678-1234-56789abcdef0"   # laptop -> watch (write)
CHUNK_HDR = 3                                           # [msg_id][idx][total]

# ─── Packet layout (crypto_packet_t, packed, little endian) ───
KYBER768_CT_SIZE = 1088
KYBER768_PK_SIZE = 1184
MLDSA65_PK_SIZE  = 1952
MAX_SENSOR_SIZE  = 64
FIXED_OVERHEAD   = 4 + 4 + 4 + KYBER768_CT_SIZE + 2 + MAX_SENSOR_SIZE + 2 + 2 + 1  # 1171
OFF_SEQ = 4
OFF_CT  = 12
OFF_ENC = 12 + KYBER768_CT_SIZE + 2
OFF_SIG = OFF_ENC + MAX_SENSOR_SIZE + 2

HERE = os.path.dirname(os.path.abspath(__file__))
STATE_FILE = os.path.join(HERE, "server_state.json")
KEYS_FILE  = os.path.join(HERE, "server_keys.json")
REPORT_INTERVAL_SECONDS = 15
REPORT_TIMEOUT_SECONDS = 7
REPORT_STATUS = {
    1: "Watch reports no valid sensor sample",
    2: "Watch reports the server key is unavailable",
    3: "Watch was busy",
    4: "Watch could not prepare the report in time",
    5: "Watch could not send the full BLE report",
}
ENROLLMENT_FILE = os.path.join(HERE, "enrolled_devices.json")


def read_json(path):
    try:
        with open(path, encoding="utf-8") as file:
            return json.load(file)
    except FileNotFoundError:
        return {}


def write_json_atomic(path, data):
    fd, temporary = tempfile.mkstemp(dir=os.path.dirname(os.path.abspath(path)))
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as file:
            json.dump(data, file, indent=2)
            file.flush()
            os.fsync(file.fileno())
        replace_and_sync(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def replace_and_sync(source, destination):
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes

        move = ctypes.WinDLL("kernel32", use_last_error=True).MoveFileExW
        move.argtypes = (wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD)
        move.restype = wintypes.BOOL
        replace_existing = 0x1
        write_through = 0x8
        if not move(os.fspath(source), os.fspath(destination), replace_existing | write_through):
            raise ctypes.WinError(ctypes.get_last_error())
        return

    os.replace(source, destination)
    directory = os.open(os.path.dirname(os.path.abspath(destination)), os.O_RDONLY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def enroll_device(raw_id, fingerprint):
    device_id = int(raw_id, 0)
    digest = bytes.fromhex(fingerprint).hex()
    if not 0 < device_id <= 0xffffffff or device_id == 0xDEADBEEF or len(digest) != 64:
        raise ValueError("expected a device ID and a full SHA-256 fingerprint from trusted UART")
    devices = read_json(ENROLLMENT_FILE)
    previous = devices.get(str(device_id))
    if previous is not None and previous != digest:
        raise ValueError(f"device ID {device_id} is already bound to another key")
    if any(key != str(device_id) and value == digest for key, value in devices.items()):
        raise ValueError("this signing key is already enrolled for a different ID")
    devices[str(device_id)] = digest
    write_json_atomic(ENROLLMENT_FILE, devices)


def parse_packet(data: bytes) -> Optional[dict]:
    sig_area = 3309
    if len(data) != FIXED_OVERHEAD + sig_area:
        return None
    fmt = f"<III{KYBER768_CT_SIZE}sH{MAX_SENSOR_SIZE}sH{sig_area}sH?"
    if struct.calcsize(fmt) != len(data):
        return None
    (device_id, seq, ts, ct, ct_len, enc, data_len, sig, sig_len, valid) = \
        struct.unpack(fmt, data)
    if ct_len != KYBER768_CT_SIZE or data_len != 32 or sig_len != sig_area:
        return None
    return {
        "device_id": device_id, "seq_number": seq, "timestamp": ts,
        "ciphertext": ct[:ct_len], "encrypted_data": enc[:data_len],
        "signature": sig[:sig_len], "valid": valid, "sig_area": sig_area,
    }


def derive_aead(shared_secret: bytes, device_id: int, seq: int):
    info = b"pqcw-aead" + struct.pack("<II", device_id, seq)
    okm = HKDF(algorithm=hashes.SHA256(), length=44,
               salt=b"PQCW-v1", info=info).derive(shared_secret)
    return okm[:32], okm[32:]


# ─── ML-DSA verification helpers ──────────────────────────────
def dsa_verify(pk: bytes, msg: bytes, sig: bytes, mode: str) -> bool:
    """fips204: standard ML-DSA.Verify with an empty context (message wrapped as 00|00|msg).
       raw:     legacy/pre-standard, message verified as-is (diagnosis only)."""
    if mode == "raw":
        f = getattr(ML_DSA_65, "_verify_internal", None) or getattr(ML_DSA_65, "verify_internal", None)
        if f is None:
            raise RuntimeError("this dilithium-py version has no internal verify function")
        return bool(f(pk, msg, sig))
    return bool(ML_DSA_65.verify(pk, msg, sig))


def dsa_probe(pk: bytes, msg: bytes, sig: bytes):
    """Try alternative conventions and report which one (if any) verifies."""
    print("    [dsa-debug] dilithium-py verify-ish methods:",
          [m for m in dir(ML_DSA_65) if "verif" in m])
    attempts = {"standard FIPS 204 (empty context)": lambda: ML_DSA_65.verify(pk, msg, sig)}
    f = getattr(ML_DSA_65, "_verify_internal", None) or getattr(ML_DSA_65, "verify_internal", None)
    if f:
        attempts["raw message, no wrapper (legacy no-ctx signing)"] = lambda: f(pk, msg, sig)
        attempts["message with 00 00 prefix added by hand"] = lambda: f(pk, b"\x00\x00" + msg, sig)
    for name, fn in attempts.items():
        try:
            res = bool(fn())
        except Exception as e:
            res = f"error: {type(e).__name__}: {e}"
        print(f"    [dsa-debug] {name}: {res}")


class Reassembler:
    def __init__(self):
        self.msg_id: Optional[int] = None
        self.total = 0
        self.parts: Dict[int, bytes] = {}
        self.t_start = 0.0
        self.last_elapsed = 0.0

    def feed(self, data: bytes) -> Optional[bytes]:
        if len(data) < CHUNK_HDR:
            return None
        mid, idx, total = data[0], data[1], data[2]
        if total == 0 or idx >= total:
            return None
        if idx == 0 or mid != self.msg_id or total != self.total:
            if idx != 0:
                log.warning(f"Chunk {idx}/{total} of unknown message {mid} — dropped")
                self.msg_id, self.parts = None, {}
                return None
            self.msg_id, self.total, self.parts = mid, total, {}
            self.t_start = time.perf_counter()
        self.parts[idx] = data[CHUNK_HDR:]
        if len(self.parts) == self.total:
            if any(i not in self.parts for i in range(self.total)):
                log.warning("Missing chunk(s) — message dropped")
                self.msg_id, self.parts = None, {}
                return None
            msg = b"".join(self.parts[i] for i in range(self.total))
            self.last_elapsed = time.perf_counter() - self.t_start
            self.msg_id, self.parts = None, {}
            return msg
        return None


class PQCServer:
    def __init__(self, args):
        self.transport_test = args.transport_test
        if not self.transport_test and not (HAVE_KEM and HAVE_AEAD and HAVE_DSA):
            raise RuntimeError("Full security requires kyber-py, cryptography, and dilithium-py")
        self.tamper = args.tamper
        self.show_wire = args.show_wire
        self.dsa_mode = "fips204"
        self.dsa_debug = args.dsa_debug
        self.replay = args.replay
        self.new_keys = args.new_keys
        self._replayed = False

        self.watches: Dict[str, BleakClient] = {}
        self.reasm: Dict[str, Reassembler] = {}
        self.watch_identity: Dict[str, tuple[int, bytes]] = {}
        self.verified_links: Dict[str, int] = {}
        self.identity_errors: Dict[str, str] = {}
        self.key_sent: set[str] = set()
        self.reading_history = None
        self.scheduled = getattr(args, "scheduled_reports", False)
        self.report_interval = getattr(args, "report_interval", REPORT_INTERVAL_SECONDS)
        self.pending_report = None
        self.poll_status = {}
        self.enrolled = {} if self.transport_test else read_json(ENROLLMENT_FILE)
        self.devices = {}
        self.device_seq: Dict[int, int] = {}
        if not self.transport_test:
            self._load_state()

        self._dk = None
        self.server_kyber_pk = b""
        self.tx_msg_id = 0

        self.accepted = 0
        self.rejected = 0
        self.test_ok = 0
        self.test_fail = 0

    # ── replay state survives server restarts ──
    def _load_state(self):
        try:
            with open(STATE_FILE, encoding="utf-8") as file:
                persisted = json.load(file)
        except FileNotFoundError:
            if os.path.exists(KEYS_FILE):
                raise RuntimeError("Replay state is missing for the existing server key. "
                                   "Restore the current state before starting the server.")
            return
        if not isinstance(persisted, dict) or not isinstance(persisted.get("seq"), dict):
            raise ValueError("Invalid replay state")
        for key, value in persisted["seq"].items():
            if (not key.isascii() or not key.isdecimal() or len(key) > 10
                    or key != str(int(key)) or not 0 < int(key) <= 0xffffffff
                    or type(value) is not int or not 0 < value <= 0xffffffff):
                raise ValueError("Invalid replay state")
            self.device_seq[int(key)] = value

    def _record(self, device_id, sensor=None):
        status = self.devices.setdefault(
            device_id, {"accepted": 0, "rejected": 0, "sensor": None, "last_received": None})
        if sensor is None:
            status["rejected"] += 1
        else:
            status["accepted"] += 1
            status["sensor"] = sensor
            status["last_received"] = datetime.now().isoformat(timespec="seconds")
            status["received_monotonic"] = time.monotonic()
        self.show_device(device_id)

    def show_device(self, device_id):
        status = self.devices.get(device_id, {})
        online = device_id in self.verified_links.values()
        sensor = status.get("sensor") or {}
        log.info("[Device %s] %s HR=%s SpO2=%s last=%s accepted=%s rejected=%s",
                 device_id, "online" if online else "offline",
                 sensor.get("heart_rate", "-"), sensor.get("spo2", "-"),
                 status.get("last_received") or "-", status.get("accepted", 0),
                 status.get("rejected", 0))

    # ── keys: persistent, so the watch can pin them ──
    def generate_server_keys(self):
        if self.transport_test:
            log.info("Transport-test mode: no server public key will be sent")
            return

        if not self.new_keys and os.path.exists(KEYS_FILE):
            try:
                with open(KEYS_FILE) as f:
                    d = json.load(f)
                self.server_kyber_pk = bytes.fromhex(d["ek"])
                self._dk = bytes.fromhex(d["dk"])
                if len(self.server_kyber_pk) != KYBER768_PK_SIZE or len(self._dk) != 2400:
                    raise ValueError("stored keypair has the wrong size")
                log.info(f"Loaded server ML-KEM keypair from server_keys.json "
                         f"(fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x})")
                return
            except Exception as e:
                raise RuntimeError(f"Could not load existing server keys: {e}") from e

        self.server_kyber_pk, self._dk = ML_KEM_768.keygen()
        if not os.path.exists(STATE_FILE):
            # A first boot interrupted between these files can safely retry.
            write_json_atomic(STATE_FILE, {"seq": self.device_seq})
        write_json_atomic(KEYS_FILE, {"ek": self.server_kyber_pk.hex(), "dk": self._dk.hex()})
        log.info("Saved new server keypair to server_keys.json (keep this file private)")
        log.info(f"NEW server ML-KEM keypair (fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x}). "
                 f"A watch paired to an older key must be re-paired (hold Button 1 while resetting it).")

    # ── message dispatch ──
    def handle_message(self, address: str, msg: bytes, elapsed: float):
        if msg[:4] == b"TEST":
            self.check_test(address, msg, elapsed)
        elif msg[:2] == b"HB" and len(msg) == 16:
            log.info(f"[{address}] heartbeat #{struct.unpack_from('<I', msg, 2)[0]}")
        elif msg[:4] == b"DPK\x00" and not self.transport_test:
            if len(msg) != 8 + MLDSA65_PK_SIZE:
                self.identity_errors[address] = "Invalid identity announcement"
                log.warning("[%s] Invalid device identity announcement", address)
                return
            device_id = struct.unpack_from("<I", msg, 4)[0]
            public_key = msg[8:]
            if self.enrolled.get(str(device_id)) != hashlib.sha256(public_key).hexdigest():
                self.identity_errors[address] = "Unenrolled or mismatched signing key"
                log.warning("[%s] Unenrolled or mismatched signing key for %s", address, device_id)
                return
            identity = (device_id, public_key)
            if self.watch_identity.setdefault(address, identity) != identity:
                log.warning("[%s] Device identity changed on an existing link", address)
                return
            self.identity_errors.pop(address, None)
            log.info("[%s] Enrolled identity %s announced, awaiting signed report", address, device_id)
        elif self.scheduled and len(msg) == 9 and msg[:4] == b"RSTS":
            request_id, code = struct.unpack_from("<IB", msg, 4)
            pending = self.pending_report
            # Status describes this request only; it never authenticates data or identity.
            if (pending is not None and pending[0] == address and pending[2] == request_id
                    and code in REPORT_STATUS and not pending[3].done()):
                pending[3].set_result(REPORT_STATUS[code])
        elif not self.transport_test and len(msg) > FIXED_OVERHEAD + 2000:
            self.process_packet(address, msg, elapsed)
        else:
            log.info(f"[{address}] message {len(msg)}B: {msg[:24].hex()}")

    def check_test(self, address: str, msg: bytes, elapsed: float):
        if len(msg) < 8:
            return
        crc_calc = zlib.crc32(msg[:-4]) & 0xFFFFFFFF
        crc_rx = struct.unpack("<I", msg[-4:])[0]
        ok = crc_calc == crc_rx and all(msg[i] == (i & 0xFF) for i in range(4, len(msg) - 4))
        if ok:
            self.test_ok += 1
            log.info(f"[{address}] TEST packet OK — {len(msg)}B, {elapsed*1000:.0f} ms "
                     f"[ok={self.test_ok} fail={self.test_fail}]")
        else:
            self.test_fail += 1
            log.error(f"[{address}] TEST packet CORRUPT [ok={self.test_ok} fail={self.test_fail}]")

    # ── the real thing ──
    def apply_tamper(self, data: bytes) -> bytes:
        if self.tamper == "none":
            return data
        off = {"hdr": OFF_SEQ, "ct": OFF_CT + 10, "data": OFF_ENC, "sig": OFF_SIG + 10}[self.tamper]
        b = bytearray(data)
        b[off] ^= 0x01
        log.warning(f"TAMPER: flipped one bit in the '{self.tamper}' field at offset {off}")
        return bytes(b)

    def process_packet(self, address: str, data: bytes, elapsed: float):
        data = self.apply_tamper(data)
        pkt = parse_packet(data)
        if pkt is None or not pkt["valid"]:
            log.error(f"[{address}] Unparseable or invalid packet ({len(data)}B)")
            self.rejected += 1
            return

        dev, seq = pkt["device_id"], pkt["seq_number"]
        header = data[:12]
        results = {}

        identity = self.watch_identity.get(address)
        if identity is None or identity[0] != dev:
            log.warning("[%s] Report does not match an enrolled identity on this link", address)
            self.rejected += 1
            return

        # 1. cheap replay pre-check (state is only committed after authentication)
        if seq <= self.device_seq.get(dev, 0):
            log.warning(f"[Device {dev}] REPLAY/out-of-order seq={seq} "
                        f"(last accepted {self.device_seq.get(dev, 0)}) — rejected")
            self.rejected += 1
            self._record(dev)
            return

        # 2. ML-DSA signature over header | KEM ciphertext | encrypted data
        pk = identity[1]
        signed_msg = header + pkt["ciphertext"] + pkt["encrypted_data"]
        try:
            sig_ok = dsa_verify(pk, signed_msg, pkt["signature"], self.dsa_mode)
        except Exception as e:
            log.error(f"ML-DSA verify error: {e}")
            sig_ok = False
        if not sig_ok:
            if self.dsa_debug:
                dsa_probe(pk, signed_msg, pkt["signature"])
            self.rejected += 1
            self._record(dev)
            return

        # 3. ML-KEM decapsulate -> HKDF -> ChaCha20-Poly1305 decrypt + tag check
        sensor = None
        request_id = 0
        try:
            ss = ML_KEM_768.decaps(self._dk, pkt["ciphertext"])
            key, nonce = derive_aead(ss, dev, seq)
            plain = ChaCha20Poly1305(key).decrypt(nonce, pkt["encrypted_data"], header)
            results["decrypt"] = True
            sensor = {"heart_rate": (plain[0] << 8) | plain[1],
                      "spo2": (plain[2] << 8) | plain[3],
                      "raw_ir": (plain[4] << 16) | (plain[5] << 8) | plain[6]}
            request_id = struct.unpack_from("<I", plain, 7)[0]
            if self.show_wire:
                print(f"    [wire] KEM ciphertext[0:16] = {pkt['ciphertext'][:16].hex()}...")
                print(f"    [wire] encrypted data       = {pkt['encrypted_data'][:16].hex()}")
                print(f"    [wire] poly1305 tag         = {pkt['encrypted_data'][16:32].hex()}")
                print(f"    [wire] signature[0:16]      = {pkt['signature'][:16].hex()}... ({len(pkt['signature'])}B)")
        except InvalidTag:
            results["decrypt"] = False
        except Exception as e:
            log.error(f"Decapsulation/decrypt error: {e}")
            results["decrypt"] = False

        if not results["decrypt"]:
            self.rejected += 1
            self._record(dev)
            print("\n" + "!" * 50)
            print("  PACKET REJECTED")
            print(f"  Device {dev}  seq {seq}")
            print("  ML-DSA signature : valid")
            print("  ChaCha20-Poly1305: decryption or authentication failed")
            if self.tamper == "none" and not results["decrypt"]:
                print("  hint: if the watch is paired to a different server key, hold Button 1")
                print("        while resetting it to re-pair, then reconnect.")
            print("!" * 50 + "\n")
            return

        pending = self.pending_report
        if self.scheduled and (pending is None or pending[:3] != (address, dev, request_id)
                               or pending[3].done()):
            log.warning("[Device %s] Report arrived outside its scheduled request", dev)
            self.rejected += 1
            self._record(dev)
            return

        next_state = {**self.device_seq, dev: seq}
        try:
            write_json_atomic(STATE_FILE, {"seq": next_state})
        except OSError as error:
            log.error("Replay state could not be committed: %s", error)
            self.rejected += 1
            self._record(dev)
            return
        self.device_seq = next_state
        self.verified_links[address] = dev
        self._record(dev, sensor)
        self.accepted += 1
        if self.scheduled:
            pending[3].set_result(True)
        if self.reading_history is not None:
            try:
                self.reading_history.record(dev, seq, self.devices[dev]["last_received"], sensor)
            except SqliteError as error:
                log.error("[Device %s] Could not archive accepted reading: %s", dev, error)

        print("\n" + "=" * 50)
        print("  PQC WEARABLE HEALTH DATA")
        print(f"  Time:        {datetime.now().strftime('%H:%M:%S')}")
        print(f"  Device ID:   {dev}")
        print(f"  Sequence:    {seq}")
        print(f"  Heart Rate:  {sensor['heart_rate']} BPM")
        print(f"  SpO2:        {sensor['spo2']} %")
        print(f"  Raw IR:      {sensor['raw_ir']}")
        print("  Signature:   valid (ML-DSA-65, FIPS 204)")
        print("  Encryption:  authenticated (ML-KEM-768 + ChaCha20-Poly1305)")
        print(f"  Accepted/rejected: {self.accepted}/{self.rejected}   (rx {elapsed*1000:.0f} ms)")
        print("=" * 50 + "\n")

        # Replay demo: resend the exact same (valid) packet once.
        if self.replay and not self._replayed:
            self._replayed = True
            print("  >>> RESENDING the same packet (replay attack) <<<")
            self.process_packet(address, data, elapsed)

    # ── BLE plumbing ──
    def notification_handler(self, address: str):
        reasm = self.reasm.setdefault(address, Reassembler())

        def handler(_char, data: bytearray):
            if self.reasm.get(address) is not reasm:
                return
            msg = reasm.feed(bytes(data))
            if msg is not None:
                self.handle_message(address, msg, reasm.last_elapsed)
        return handler

    async def send_chunked(self, client: BleakClient, data: bytes, *, log_transfer=True):
        mtu = getattr(client, "mtu_size", 23) or 23
        payload = max(min(mtu - 3, 244) - CHUNK_HDR, 17)
        total = (len(data) + payload - 1) // payload
        self.tx_msg_id = (self.tx_msg_id + 1) & 0xFF
        msg_id = self.tx_msg_id
        for i in range(total):
            frame = bytes([msg_id, i, total]) + data[i * payload:(i + 1) * payload]
            await client.write_gatt_char(RX_CHAR_UUID, frame, response=True)
        if log_transfer:
            log.info(f"Sent {len(data)}B to watch in {total} chunks (MTU {mtu})")

    async def request_report(self, address, device, client):
        request_id = secrets.randbelow(2**32 - 1) + 1
        result = asyncio.get_running_loop().create_future()
        self.pending_report = (address, device, request_id, result)
        self.poll_status[device] = "Awaiting report"
        try:
            async with asyncio.timeout(REPORT_TIMEOUT_SECONDS):
                await self.send_chunked(client, struct.pack("<4sI", b"RPT1", request_id),
                                        log_transfer=False)
                outcome = await result
                if outcome is True:
                    self.poll_status[device] = "Report accepted"
                    return
                self.poll_status[device] = outcome or "Disconnected during request"
                log.info("[Device %s] %s", device, self.poll_status[device])
        except TimeoutError:
            self.poll_status[device] = "No report received in this turn"
            log.info("[Device %s] No authenticated report in its turn", device)
        except Exception as error:
            self.poll_status[device] = "Could not send report request"
            log.warning("[Device %s] Report request failed: %s", device, error)
        finally:
            self.pending_report = None

    async def report_scheduler(self):
        loop = asyncio.get_running_loop()
        next_due = {}
        while True:
            # Each eligible enrolled ID gets one turn before any ID gets another.
            candidates = {}
            for address, identity in tuple(self.watch_identity.items()):
                client = self.watches.get(address)
                if client is not None and client.is_connected and address in self.key_sent:
                    candidates.setdefault(identity[0], (address, client))
            for device, (address, client) in candidates.items():
                if (loop.time() < next_due.get(device, 0) or
                    self.watches.get(address) is not client or not client.is_connected):
                    continue
                next_due[device] = loop.time() + self.report_interval
                await self.request_report(address, device, client)
            await asyncio.sleep(0.2)

    async def connect_watch(self, device, name: str):
        address = device.address
        log.info(f"Connecting to {name} [{address}]...")
        client = BleakClient(device)
        try:
            await client.connect()
            log.info(f"Connected to {name} [{address}]")
            self.watches[address] = client
            self.reasm[address] = Reassembler()
            self.watch_identity.pop(address, None)

            await client.start_notify(TX_CHAR_UUID, self.notification_handler(address))
            log.info(f"Subscribed to {name} notifications")

            if not self.transport_test:
                log.info(f"Sending server PK (fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x})...")
                await self.send_chunked(client, self.server_kyber_pk)
                self.key_sent.add(address)

            while client.is_connected:
                await asyncio.sleep(1.0)
        except Exception as e:
            log.error(f"Connection to {name} failed: {e}")
        finally:
            self.watches.pop(address, None)
            self.reasm.pop(address, None)
            self.watch_identity.pop(address, None)
            self.identity_errors.pop(address, None)
            self.key_sent.discard(address)
            pending = self.pending_report
            if pending is not None and pending[0] == address and not pending[3].done():
                pending[3].set_result(False)
            device_id = self.verified_links.pop(address, None)
            if device_id is not None:
                self.show_device(device_id)
            try:
                if client.is_connected:
                    await client.disconnect()
            except Exception as error:
                log.warning("[%s] BLE cleanup failed: %s", address, error)
            log.info(f"Disconnected from {name} [{address}]")

    async def scan_and_connect(self):
        log.info(f"Scanning for '{DEVICE_NAME}' devices... (Ctrl+C to stop)\n")
        tasks: Dict[str, asyncio.Task] = {}
        try:
            while True:
                try:
                    found = await BleakScanner.discover(timeout=5.0, return_adv=True)
                    for address, (device, adv) in found.items():
                        name = adv.local_name or device.name
                        uuids = [u.lower() for u in (adv.service_uuids or [])]
                        if name != DEVICE_NAME and SERVICE_UUID not in uuids:
                            continue
                        if address in self.watches or address in tasks:
                            continue
                        log.info(f"Found {DEVICE_NAME} [{address}]")
                        tasks[address] = asyncio.create_task(
                            self.connect_watch(device, name or DEVICE_NAME))
                    for addr in [a for a, t in tasks.items() if t.done()]:
                        del tasks[addr]
                    await asyncio.sleep(2.0)
                except asyncio.CancelledError:
                    raise
                except Exception as e:
                    log.error(f"Scan error: {e}")
                    await asyncio.sleep(5.0)
        finally:
            for t in tasks.values():
                t.cancel()
            await asyncio.gather(*tasks.values(), return_exceptions=True)

    async def dashboard_snapshot(self):
        now = time.monotonic()
        connected = {address for address, client in self.watches.items() if client.is_connected}
        announced = {identity[0]: address for address, identity in self.watch_identity.items()
                     if address in connected}
        verified = {device: address for address, device in self.verified_links.items()
                    if address in connected}
        devices = []
        for device in sorted(map(int, self.enrolled)):
            status = self.devices.get(device, {})
            age = now - status["received_monotonic"] if "received_monotonic" in status else None
            address = verified.get(device, announced.get(device))
            devices.append({
                "id": device, "address": address, "server_key_sent": address in self.key_sent,
                "authenticated": device in verified,
                "request_status": self.poll_status.get(device),
                "fresh_seconds": self.report_interval * 2 if self.scheduled else 15,
                "sensor": status.get("sensor"), "last_received": status.get("last_received"),
                "sample_age_seconds": int(age) if age is not None else None,
                "sequence": self.device_seq.get(device),
                "accepted": status.get("accepted", 0), "rejected": status.get("rejected", 0),
            })
        unidentified = [{"address": address,
                         "status": self.identity_errors.get(address, "Awaiting identity")}
                        for address in sorted(connected - set(announced.values())
                                              - set(verified.values()))]
        mode = "Transport test" if self.transport_test else "Full crypto"
        if self.scheduled:
            mode += " · scheduled reports"
        return {"mode": mode,
                "connections": len(connected), "devices": devices, "unidentified": unidentified}

    async def dashboard_history(self, device_id, before):
        if str(device_id) not in self.enrolled or self.reading_history is None:
            return {"readings": [], "next_before": None}
        return self.reading_history.page(device_id, before)

    async def run_links(self):
        if not self.scheduled:
            await self.scan_and_connect()
            return
        async with asyncio.TaskGroup() as tasks:
            tasks.create_task(self.report_scheduler())
            tasks.create_task(self.scan_and_connect())

    async def run(self, dashboard=False):
        print("\n" + "=" * 50)
        print("  PQC WEARABLE HEALTH MONITOR SERVER")
        print(f"  Mode: {'TRANSPORT TEST' if self.transport_test else 'FULL CRYPTO'}")
        print(f"  ML-KEM: {HAVE_KEM}  ML-DSA verify: {HAVE_DSA}  AEAD: {HAVE_AEAD}")
        print(f"  Signature convention: {self.dsa_mode}")
        if self.tamper != "none":
            print(f"  TAMPER MODE: flipping a bit in '{self.tamper}'")
        if self.replay:
            print("  REPLAY DEMO: the first accepted packet will be resent once")
        print("=" * 50 + "\n")
        self.generate_server_keys()
        if dashboard:
            from dashboard import open_history, serve_dashboard
            with open_history() as history:
                self.reading_history = history
                try:
                    with serve_dashboard(self.dashboard_snapshot, history=self.dashboard_history):
                        await self.run_links()
                finally:
                    self.reading_history = None
        else:
            await self.run_links()


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--transport-test", action="store_true")
    ap.add_argument("--dashboard", action="store_true", help="serve the local device dashboard")
    ap.add_argument("--legacy-push", action="store_true", help="receive reports from older firmware")
    ap.add_argument("--report-interval", type=int, default=REPORT_INTERVAL_SECONDS, metavar="SECONDS",
                    help="minimum interval between requests to the same device (default: 15)")
    ap.add_argument("--new-keys", action="store_true",
                    help="generate a fresh server keypair (a paired watch must then be re-paired)")
    ap.add_argument("--tamper", choices=["none", "hdr", "ct", "data", "sig"], default="none")
    ap.add_argument("--show-wire", action="store_true")
    ap.add_argument("--enroll", nargs=2, metavar=("DEVICE_ID", "SHA256"),
                    help="bind an ID to the fingerprint shown on trusted board UART and exit")
    ap.add_argument("--dsa-debug", action="store_true",
                    help="when a signature fails, try alternative verification conventions")
    ap.add_argument("--replay", action="store_true",
                    help="resend the first accepted packet once to show replay rejection")
    args = ap.parse_args()
    if args.report_interval <= 0:
        ap.error("--report-interval must be positive")
    try:
        if args.enroll:
            enroll_device(*args.enroll)
            print(f"Enrolled device {args.enroll[0]}")
            return
        args.scheduled_reports = not (args.legacy_push or args.transport_test)
        await PQCServer(args).run(dashboard=args.dashboard)
    except (ValueError, RuntimeError, OSError, SqliteError) as error:
        ap.exit(1, f"Server stopped: {error}\n")


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        log.info("Shutting down server...")
