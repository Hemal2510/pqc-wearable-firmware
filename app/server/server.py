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
          --reset-state              forget replay counters (after erasing the watch)
          --replay                   resend the first accepted packet once (replay demo)
          --dsa-mode fips204|raw     signature convention (raw = legacy no-context, diagnosis only)
          --dsa-debug                when a signature fails, try alternative conventions
          --transport-test           BLE pipe test only
"""

import argparse
import asyncio
import hashlib
import json
import logging
import os
import sqlite3
import struct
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


def parse_packet(data: bytes) -> Optional[dict]:
    sig_area = len(data) - FIXED_OVERHEAD
    if sig_area < 2000 or sig_area > 5000:
        return None
    fmt = f"<III{KYBER768_CT_SIZE}sH{MAX_SENSOR_SIZE}sH{sig_area}sH?"
    if struct.calcsize(fmt) != len(data):
        return None
    (device_id, seq, ts, ct, ct_len, enc, data_len, sig, sig_len, valid) = \
        struct.unpack(fmt, data)
    if ct_len != KYBER768_CT_SIZE or data_len > MAX_SENSOR_SIZE or sig_len > sig_area:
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
        if total == 0:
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
        if not self.transport_test and not (HAVE_KEM and HAVE_DSA and HAVE_AEAD):
            raise RuntimeError("Authenticated reporting requires kyber-py, dilithium-py and cryptography")
        self.tamper = args.tamper
        self.show_wire = args.show_wire
        self.dsa_mode = args.dsa_mode
        self.dsa_debug = args.dsa_debug
        self.replay = args.replay
        self.measurement_events = getattr(args, "measurement_events", None)
        self.new_keys = args.new_keys
        self._replayed = False

        self.watches: Dict[str, BleakClient] = {}
        self.reasm: Dict[str, Reassembler] = {}
        self.watch_pk: Dict[str, bytes] = {}
        if not self.transport_test:
            self.replay_db = self._open_replay_state(args.reset_state)

        self._dk = None
        self.server_kyber_pk = b""
        self.tx_msg_id = 0

        self.accepted = 0
        self.rejected = 0
        self.test_ok = 0
        self.test_fail = 0

    # ── replay state survives server restarts ──
    def _open_replay_state(self, reset: bool):
        # Retain existing counters on the first start with the SQLite store.
        db = sqlite3.connect(STATE_FILE + ".sqlite3")
        try:
            db.execute("PRAGMA synchronous = FULL")
            with db:
                db.execute("BEGIN IMMEDIATE")
                exists = db.execute(
                    "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'replay'"
                ).fetchone()
                if exists is None:
                    db.execute("CREATE TABLE replay (device INTEGER PRIMARY KEY, sequence INTEGER NOT NULL)")
                    if not reset:
                        try:
                            with open(STATE_FILE, encoding="utf-8") as f:
                                previous = json.load(f)["seq"]
                        except FileNotFoundError:
                            previous = {}
                        for device, sequence in previous.items():
                            device = int(device)
                            if not 0 <= device <= 0xffffffff or type(sequence) is not int or not 0 <= sequence <= 0xffffffff:
                                raise ValueError("Invalid legacy replay counter")
                            db.execute("INSERT INTO replay VALUES (?, ?)", (device, sequence))
                if reset:
                    db.execute("DELETE FROM replay")
            return db
        except Exception:
            db.close()
            raise

    def _last_sequence(self, device: int) -> int:
        row = self.replay_db.execute(
            "SELECT sequence FROM replay WHERE device = ?", (device,)
        ).fetchone()
        return row[0] if row else 0

    def _commit_sequence(self, device: int, sequence: int) -> bool:
        with self.replay_db:
            changed = self.replay_db.execute(
                "INSERT INTO replay VALUES (?, ?) ON CONFLICT(device) DO UPDATE "
                "SET sequence = excluded.sequence WHERE excluded.sequence > replay.sequence",
                (device, sequence),
            ).rowcount
        return changed == 1

    # ── keys: persistent, so the watch can pin them ──
    def generate_server_keys(self):
        if self.transport_test:
            self.server_kyber_pk = bytes((i * 7) & 0xFF for i in range(KYBER768_PK_SIZE))
            log.info("Transport-test mode: dummy server PK (not a valid ML-KEM key)")
            return

        if not self.new_keys and os.path.exists(KEYS_FILE):
            try:
                with open(KEYS_FILE) as f:
                    d = json.load(f)
                self.server_kyber_pk = bytes.fromhex(d["ek"])
                self._dk = bytes.fromhex(d["dk"])
                if len(self.server_kyber_pk) != KYBER768_PK_SIZE:
                    raise ValueError("stored public key has the wrong size")
                log.info(f"Loaded server ML-KEM keypair from server_keys.json "
                         f"(fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x})")
                return
            except Exception as e:
                log.warning(f"Could not load {KEYS_FILE}: {e} — generating a new keypair")

        self.server_kyber_pk, self._dk = ML_KEM_768.keygen()
        try:
            with open(KEYS_FILE, "w") as f:
                json.dump({"ek": self.server_kyber_pk.hex(), "dk": self._dk.hex()}, f)
            log.info("Saved new server keypair to server_keys.json (keep this file private)")
        except Exception as e:
            log.warning(f"Could not save keypair: {e}")
        log.info(f"NEW server ML-KEM keypair (fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x}). "
                 f"A watch paired to an older key must be re-paired (hold Button 1 while resetting it).")

    # ── message dispatch ──
    def handle_message(self, address: str, msg: bytes, elapsed: float):
        if msg[:4] == b"TEST":
            self.check_test(address, msg, elapsed)
        elif msg[:2] == b"HB" and len(msg) == 16:
            log.info(f"[{address}] heartbeat #{struct.unpack_from('<I', msg, 2)[0]}")
        elif msg[:4] == b"DPK\x00":
            if len(msg) == 4 + MLDSA65_PK_SIZE:
                self.watch_pk[address] = bytes(msg[4:])
                self.record_link_event(address, "watch_key_received")
                log.info(f"[{address}] Watch ML-DSA public key received "
                         f"({MLDSA65_PK_SIZE}B, sha256={hashlib.sha256(msg[4:]).hexdigest()[:16]})")
            else:
                log.warning(f"[{address}] Bad DPK message length {len(msg)}")
        elif not self.transport_test and len(msg) > FIXED_OVERHEAD + 2000:
            self.process_packet(address, msg, elapsed)
        else:
            log.info(f"[{address}] message {len(msg)}B: {msg[:24].hex()}")

    def check_test(self, address: str, msg: bytes, elapsed: float):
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
        received_ns = time.monotonic_ns() if self.measurement_events else None
        data = self.apply_tamper(data)
        pkt = parse_packet(data)
        if pkt is None or not pkt["valid"]:
            log.error(f"[{address}] Unparseable or invalid packet ({len(data)}B)")
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "invalid")
            return

        dev, seq = pkt["device_id"], pkt["seq_number"]
        header = data[:12]
        results = {}

        # 1. cheap replay pre-check (state is only committed after authentication)
        try:
            last_sequence = self._last_sequence(dev)
        except sqlite3.Error:
            log.exception("Replay state unavailable")
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "state_rejected", pkt)
            return
        if seq <= last_sequence:
            log.warning(f"[Device {dev}] REPLAY/out-of-order seq={seq} "
                        f"(last accepted {last_sequence}) — rejected")
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "sequence_rejected", pkt)
            return

        # 2. ML-DSA signature over header | KEM ciphertext | encrypted data
        pk = self.watch_pk.get(address)
        if not HAVE_DSA:
            results["signature"] = False
        elif pk is None:
            results["signature"] = False
            log.warning("Watch public key not received yet — cannot verify signature")
        else:
            t0 = time.perf_counter()
            signed_msg = header + pkt["ciphertext"] + pkt["encrypted_data"]
            try:
                results["signature"] = dsa_verify(pk, signed_msg, pkt["signature"], self.dsa_mode)
            except Exception as e:
                log.error(f"ML-DSA verify error: {e}")
                results["signature"] = False
            log.info(f"ML-DSA verify [{self.dsa_mode}]: {results['signature']} "
                     f"({(time.perf_counter()-t0)*1000:.0f} ms, signed message {len(signed_msg)} B)")
            if self.dsa_debug and not results["signature"]:
                dsa_probe(pk, signed_msg, pkt["signature"])

        # 3. ML-KEM decapsulate -> HKDF -> ChaCha20-Poly1305 decrypt + tag check
        sensor = None
        try:
            ss = ML_KEM_768.decaps(self._dk, pkt["ciphertext"])
            key, nonce = derive_aead(ss, dev, seq)
            plain = ChaCha20Poly1305(key).decrypt(nonce, pkt["encrypted_data"], header)
            results["decrypt"] = True
            sensor = {"heart_rate": (plain[0] << 8) | plain[1],
                      "spo2": (plain[2] << 8) | plain[3],
                      "raw_ir": (plain[4] << 16) | (plain[5] << 8) | plain[6]}
            if self.show_wire:
                print(f"    [wire] KEM ciphertext[0:16] = {pkt['ciphertext'][:16].hex()}...")
                print(f"    [wire] shared secret sha256 = {hashlib.sha256(ss).hexdigest()[:24]}...")
                print(f"    [wire] encrypted data       = {pkt['encrypted_data'][:16].hex()}")
                print(f"    [wire] poly1305 tag         = {pkt['encrypted_data'][16:32].hex()}")
                print(f"    [wire] signature[0:16]      = {pkt['signature'][:16].hex()}... ({len(pkt['signature'])}B)")
        except InvalidTag:
            results["decrypt"] = False
        except Exception as e:
            log.error(f"Decapsulation/decrypt error: {e}")
            results["decrypt"] = False

        sig_ok = results["signature"]
        accepted = results["decrypt"] and sig_ok is True

        if not accepted:
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "auth_rejected", pkt, sig_ok)
            print("\n" + "!" * 50)
            print("  PACKET REJECTED")
            print(f"  Device {dev}  seq {seq}")
            print(f"  ML-DSA signature : {'✓ valid' if sig_ok else ('— not checked' if sig_ok is None else '✗ INVALID')}")
            print(f"  ChaCha20-Poly1305: {'✓ authentic' if results['decrypt'] else '✗ TAG MISMATCH (tampered or wrong key)'}")
            if self.tamper == "none" and not results["decrypt"]:
                print("  hint: if the watch is paired to a different server key, hold Button 1")
                print("        while resetting it to re-pair, then reconnect.")
            print("!" * 50 + "\n")
            return

        try:
            committed = self._commit_sequence(dev, seq)
        except sqlite3.Error:
            log.exception("Could not commit replay state")
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "state_rejected", pkt, sig_ok)
            return
        if not committed:
            self.rejected += 1
            self.record_measurement(received_ns, elapsed, len(data), "sequence_rejected", pkt, sig_ok)
            return
        self.accepted += 1
        self.record_measurement(received_ns, elapsed, len(data), "accepted", pkt, sig_ok)

        if sig_ok:
            sig_txt = ("✓ VALID (ML-DSA-65, FIPS 204)" if self.dsa_mode == "fips204"
                       else "✓ VALID (raw/legacy no-context — NOT standard FIPS 204)")
        else:
            sig_txt = "— not checked"

        print("\n" + "=" * 50)
        print("  PQC WEARABLE — HEALTH DATA")
        print(f"  Time:        {datetime.now().strftime('%H:%M:%S')}")
        print(f"  Device ID:   {dev}")
        print(f"  Sequence:    {seq}")
        print(f"  Heart Rate:  {sensor['heart_rate']} BPM")
        print(f"  SpO2:        {sensor['spo2']} %")
        print(f"  Raw IR:      {sensor['raw_ir']}")
        print(f"  Signature:   {sig_txt}")
        print("  Encryption:  ✓ authentic (ML-KEM-768 + ChaCha20-Poly1305)")
        print(f"  Accepted/rejected: {self.accepted}/{self.rejected}   (rx {elapsed*1000:.0f} ms)")
        print("=" * 50 + "\n")

        # Replay demo: resend the exact same (valid) packet once.
        if self.replay and not self._replayed:
            self._replayed = True
            print("  >>> RESENDING the same packet (replay attack) <<<")
            self.process_packet(address, data, elapsed)

    # ── BLE plumbing ──
    def record_measurement(self, received_ns, elapsed, size, status, packet=None, signature=None):
        if received_ns is None:
            return
        event = {
            "received_monotonic_ns": received_ns,
            "decision_monotonic_ns": time.monotonic_ns(),
            "reassembly_s": elapsed,
            "packet_bytes": size,
            "status": status,
            "signature_verified": signature,
        }
        if packet is not None:
            event.update(device_id=packet["device_id"], sequence=packet["seq_number"],
                         device_uptime_ms=packet["timestamp"])
        self.write_measurement_event(event)

    def record_link_event(self, address, stage):
        if self.measurement_events:
            self.write_measurement_event({"kind": "link", "stage": stage, "address": address,
                                          "monotonic_ns": time.monotonic_ns()})

    def write_measurement_event(self, event):
        try:
            with open(self.measurement_events, "a", encoding="utf-8") as stream:
                stream.write(json.dumps(event) + "\n")
        except OSError as exc:
            log.error("Measurement event write failed: %s", exc)

    def notification_handler(self, address: str):
        reasm = self.reasm.setdefault(address, Reassembler())

        def handler(_char, data: bytearray):
            msg = reasm.feed(bytes(data))
            if msg is not None:
                self.handle_message(address, msg, reasm.last_elapsed)
        return handler

    async def send_chunked(self, client: BleakClient, data: bytes):
        mtu = getattr(client, "mtu_size", 23) or 23
        payload = max(min(mtu - 3, 244) - CHUNK_HDR, 17)
        total = (len(data) + payload - 1) // payload
        self.tx_msg_id = (self.tx_msg_id + 1) & 0xFF
        for i in range(total):
            frame = bytes([self.tx_msg_id, i, total]) + data[i * payload:(i + 1) * payload]
            await client.write_gatt_char(RX_CHAR_UUID, frame, response=True)
        log.info(f"Sent {len(data)}B to watch in {total} chunks (MTU {mtu})")

    async def connect_watch(self, address: str, name: str):
        log.info(f"Connecting to {name} [{address}]...")
        client = BleakClient(address)
        self.record_link_event(address, "connecting")
        try:
            await client.connect()
            self.record_link_event(address, "connected")
            log.info(f"Connected to {name} [{address}]")
            self.watches[address] = client
            self.reasm[address] = Reassembler()
            self.watch_pk.pop(address, None)      # the watch resends its key on every connection

            await client.start_notify(TX_CHAR_UUID, self.notification_handler(address))
            self.record_link_event(address, "subscribed")
            log.info(f"Subscribed to {name} notifications")

            log.info(f"Sending server PK (fingerprint 0x{zlib.crc32(self.server_kyber_pk):08x})...")
            await self.send_chunked(client, self.server_kyber_pk)
            self.record_link_event(address, "server_key_sent")

            while client.is_connected:
                await asyncio.sleep(1.0)
        except Exception as e:
            self.record_link_event(address, "connection_error")
            log.error(f"Connection to {name} failed: {e}")
        finally:
            self.watches.pop(address, None)
            self.reasm.pop(address, None)
            self.record_link_event(address, "disconnected")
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
                            self.connect_watch(address, name or DEVICE_NAME))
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
            for client in list(self.watches.values()):
                try:
                    await client.disconnect()
                except Exception:
                    pass

    async def run(self):
        print("\n" + "=" * 50)
        print("  PQC WEARABLE HEALTH MONITOR SERVER")
        print(f"  Mode: {'TRANSPORT TEST' if self.transport_test else 'FULL CRYPTO'}")
        print(f"  ML-KEM: {HAVE_KEM}  ML-DSA verify: {HAVE_DSA}  AEAD: {HAVE_AEAD}")
        print(f"  Signature convention: {self.dsa_mode}")
        if self.dsa_mode == "raw":
            print("  WARNING: raw mode is a diagnostic; it is not standard FIPS 204")
        if self.tamper != "none":
            print(f"  TAMPER MODE: flipping a bit in '{self.tamper}'")
        if self.replay:
            print("  REPLAY DEMO: the first accepted packet will be resent once")
        print("=" * 50 + "\n")
        self.generate_server_keys()
        await self.scan_and_connect()


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--transport-test", action="store_true")
    ap.add_argument("--new-keys", action="store_true",
                    help="generate a fresh server keypair (a paired watch must then be re-paired)")
    ap.add_argument("--tamper", choices=["none", "hdr", "ct", "data", "sig"], default="none")
    ap.add_argument("--show-wire", action="store_true")
    ap.add_argument("--reset-state", action="store_true",
                    help="forget replay counters (use after erasing the watch)")
    ap.add_argument("--dsa-mode", choices=["fips204", "raw"], default="fips204")
    ap.add_argument("--dsa-debug", action="store_true",
                    help="when a signature fails, try alternative verification conventions")
    ap.add_argument("--replay", action="store_true",
                    help="resend the first accepted packet once to show replay rejection")
    ap.add_argument("--measurement-events", help="append packet outcomes to a JSONL file")
    args = ap.parse_args()
    if args.measurement_events and (
        not HAVE_DSA or args.dsa_mode != "fips204" or args.transport_test
        or args.tamper != "none" or args.replay
    ):
        ap.error("measurement events require normal reporting with FIPS 204 verification")
    try:
        server = PQCServer(args)
    except (RuntimeError, sqlite3.Error, OSError, ValueError, KeyError, AttributeError) as e:
        ap.error(str(e))
    try:
        await server.run()
    finally:
        if not server.transport_test:
            server.replay_db.close()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        log.info("Shutting down server...")