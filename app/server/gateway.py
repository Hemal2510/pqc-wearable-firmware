"""MCU-only multi-wearable gateway. Run gateway.py --help for setup."""
import argparse
import asyncio
from collections import Counter
from contextlib import closing, nullcontext
from datetime import datetime, timezone
import hashlib
import logging
import os
from pathlib import Path
import sqlite3
import struct
from threading import Lock
import time

from bleak import BleakClient, BleakScanner
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.exceptions import InvalidTag
from dilithium_py.ml_dsa import ML_DSA_65
from kyber_py.ml_kem import ML_KEM_768

from dashboard import serve_dashboard
from server import (DEVICE_NAME, SERVICE_UUID, TX_CHAR_UUID, RX_CHAR_UUID,
                    OFF_ENC, derive_aead, parse_packet)

LOG = logging.getLogger("gateway")
REPORT_BYTES = 4480
PUBLIC_KEY_BYTES = 1952
MESSAGE_TIMEOUT = 5.0
SCHEMA_VERSION = 1

# The pinned ML-DSA library can use a module-level mutable SHAKE wrapper.
DSA_VERIFY_LOCK = Lock()


class Store:
    """The explicit initialization command is the only path that creates state."""

    def __init__(self, path):
        self.path = Path(path).resolve()
        with closing(self.connect()) as db:
            if (db.execute("PRAGMA user_version").fetchone()[0] != SCHEMA_VERSION or
                    db.execute("PRAGMA quick_check").fetchall() != [("ok",)] or
                    db.execute("PRAGMA foreign_key_check").fetchone() is not None):
                raise ValueError("Invalid gateway database")
            key = db.execute("SELECT public, private FROM gateway_key WHERE id = 1").fetchone()
            if key is None or tuple(map(len, key)) != (1184, 2400):
                raise ValueError("Missing or invalid server key")
            self.public, self.private = key
            self.enrolled = dict(db.execute("SELECT device, fingerprint FROM devices"))
            if db.execute("""
                SELECT 1 FROM devices d WHERE d.sequence != COALESCE(
                    (SELECT max(r.sequence) FROM readings r WHERE r.device_id = d.device), 0)
                LIMIT 1
            """).fetchone():
                raise ValueError("Replay state and reading history disagree")

    def connect(self):
        db = sqlite3.connect(self.path.as_uri() + "?mode=rw", uri=True)
        try:
            db.execute("PRAGMA foreign_keys=ON")
            db.execute("PRAGMA synchronous=FULL")
            return db
        except BaseException:
            db.close()
            raise

    @classmethod
    def initialize(cls, path):
        path = Path(path).resolve()
        public, private = ML_KEM_768.keygen()
        fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        os.close(fd)
        with closing(sqlite3.connect(path)) as db:
            db.execute("PRAGMA journal_mode=WAL")
            db.execute("PRAGMA synchronous=FULL")
            db.executescript("""
                BEGIN IMMEDIATE;
                CREATE TABLE gateway_key (
                    id INTEGER PRIMARY KEY CHECK (id = 1),
                    public BLOB NOT NULL CHECK (length(public) = 1184),
                    private BLOB NOT NULL CHECK (length(private) = 2400)
                );
                CREATE TABLE devices (
                    device INTEGER PRIMARY KEY CHECK (device BETWEEN 1 AND 4294967295
                        AND device != 3735928559),
                    fingerprint TEXT NOT NULL UNIQUE CHECK (length(fingerprint) = 64),
                    sequence INTEGER NOT NULL DEFAULT 0 CHECK (sequence BETWEEN 0 AND 4294967295)
                );
                CREATE TABLE readings (
                    device_id INTEGER NOT NULL REFERENCES devices(device),
                    sequence INTEGER NOT NULL CHECK (sequence BETWEEN 1 AND 4294967295),
                    received_at TEXT NOT NULL, report_uptime_ms INTEGER NOT NULL,
                    heart_rate INTEGER NOT NULL, spo2 INTEGER NOT NULL, raw_ir INTEGER NOT NULL,
                    synthetic INTEGER NOT NULL, interval INTEGER NOT NULL,
                    PRIMARY KEY (device_id, sequence)
                );
            """)
            db.execute("INSERT INTO gateway_key VALUES (1, ?, ?)", (public, private))
            db.execute(f"PRAGMA user_version={SCHEMA_VERSION}")
            db.commit()
        return cls(path)

    def enroll(self, device, fingerprint):
        digest = bytes.fromhex(fingerprint).hex()
        if len(digest) != 64:
            raise ValueError("Expected the full SHA-256 fingerprint from trusted UART")
        with closing(self.connect()) as db, db:
            db.execute("""
                INSERT INTO devices(device, fingerprint) VALUES (?, ?)
                ON CONFLICT(device) DO NOTHING
            """, (device, digest))
            stored = db.execute("SELECT fingerprint FROM devices WHERE device=?", (device,)).fetchone()
            if stored != (digest,):
                raise ValueError("Device ID already enrolled to a different key")

    def last_sequence(self, device):
        with closing(self.connect()) as db:
            return db.execute("SELECT sequence FROM devices WHERE device=?", (device,)).fetchone()[0]

    def commit(self, device, seq, timestamp, received_at, sensor):
        with closing(self.connect()) as db, db:
            updated = db.execute("""
                UPDATE devices SET sequence = ? WHERE device = ? AND sequence < ?
            """, (seq, device, seq))
            if updated.rowcount != 1:
                return False
            db.execute("INSERT INTO readings VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                       (device, seq, received_at, timestamp, sensor["heart_rate"],
                        sensor["spo2"], sensor["raw_ir"], sensor["synthetic"], sensor["interval"]))
        return True

    def page(self, device, before, size=50):
        with closing(self.connect()) as db:
            db.row_factory = sqlite3.Row
            rows = db.execute("""
                SELECT sequence, received_at, report_uptime_ms, heart_rate, spo2, raw_ir, synthetic, interval
                FROM readings WHERE device_id = ? AND sequence < ?
                ORDER BY sequence DESC LIMIT ?
            """, (device, before, size + 1)).fetchall()
        return {"readings": [dict(row) for row in rows[:size]],
                "next_before": rows[size - 1]["sequence"] if len(rows) > size else None}


class Fragments:
    def __init__(self):
        self.clear()

    def clear(self):
        self.mid = None
        self.parts = bytearray()
        self.expected = 0
        self.total = 0
        self.started_at = None

    def feed(self, frame, mtu):
        if not 4 <= len(frame) <= min(mtu - 3, 250):
            raise ValueError("fragment_size")
        mid, index, total = frame[:3]
        if total == 0 or index >= total:
            raise ValueError("fragment_index")
        if index == 0:
            self.clear()
            self.mid, self.total = mid, total
            self.started_at = time.perf_counter()
        if (mid != self.mid or total != self.total or index != self.expected or
                len(self.parts) + len(frame) - 3 > REPORT_BYTES):
            raise ValueError("fragment_sequence")
        self.parts.extend(frame[3:])
        self.expected += 1
        if self.expected == self.total:
            message = bytes(self.parts)
            elapsed = time.perf_counter() - self.started_at
            self.clear()
            return message, elapsed
        return None


class Link:
    def __init__(self, address):
        self.address = address
        self.fragments = Fragments()
        self.expiry = None
        self.queue = asyncio.Queue(maxsize=2)
        self.mtu = 23
        self.device = None
        self.public = None
        self.authenticated = False
        self.status = "Connecting"
        self.interval = None
        self.sensor_valid = None
        self.synthetic = None
        self.connected = False
        self.provisioned = asyncio.Event()
        self.closed = False


class Gateway:
    def __init__(self, store, workers=2, max_links=8):
        self.store = store
        self.slots = asyncio.Semaphore(workers)
        self.max_links = max_links
        self.links = {}
        self.owners = {}
        self.stats = Counter()
        self.devices = {}
        self.message_id = 0
        for device in store.enrolled:
            page = store.page(device, 2**32, size=1)
            if page["readings"]:
                row = page["readings"][0]
                sensor = {field: row[field] for field in ("heart_rate", "spo2", "raw_ir", "synthetic", "interval")}
                self.devices[device] = {"sequence": row["sequence"], "sensor": sensor,
                                        "last_received": row["received_at"]}

    def reject(self, link, reason):
        self.stats[reason] += 1
        if link.device is not None:
            data = self.devices.setdefault(link.device, {})
            data["rejected"] = data.get("rejected", 0) + 1

    def expire(self, link):
        link.expiry = None
        link.fragments.clear()
        self.reject(link, "incomplete")

    def receive(self, link, frame):
        if link.closed:
            return
        if len(frame) >= 3 and frame[1] == 0:
            if link.expiry is not None:
                link.expiry.cancel()
                self.expire(link)
            link.expiry = asyncio.get_running_loop().call_later(MESSAGE_TIMEOUT, self.expire, link)
        try:
            message = link.fragments.feed(frame, link.mtu)
        except ValueError as error:
            self.reject(link, str(error))
        else:
            if message is None:
                return
            self.dispatch(link, *message)
        link.fragments.clear()
        if link.expiry is not None:
            link.expiry.cancel()
            link.expiry = None

    def dispatch(self, link, message, receive_seconds=0.0):
        if len(message) == 8 + PUBLIC_KEY_BYTES and message.startswith(b"DPK\0"):
            device = struct.unpack_from("<I", message, 4)[0]
            public = message[8:]
            if self.store.enrolled.get(device) != hashlib.sha256(public).hexdigest():
                link.status = "Identity not enrolled or fingerprint mismatch"
                self.reject(link, "enrollment")
                return
            if link.device is not None and link.device != device:
                self.reject(link, "identity_change")
                return
            link.device, link.public = device, public
            link.status = "Watch confirmed server key · enrolled identity announced"
            link.provisioned.set()
            return
        if len(message) == 8 and message.startswith(b"WST1") and link.device is not None:
            valid, synthetic, interval = struct.unpack_from("<BBH", message, 4)
            if valid in (0, 1) and synthetic in (0, 1) and 1 <= interval <= 3600:
                link.sensor_valid, link.synthetic, link.interval = bool(valid), bool(synthetic), interval
            else:
                self.reject(link, "invalid_status")
            return
        if len(message) != REPORT_BYTES or link.device is None or link.mtu < 24:
            self.reject(link, "unsupported_mtu" if link.mtu < 24 else "unexpected_message")
            return
        try:
            link.queue.put_nowait((message, datetime.now(timezone.utc).isoformat(),
                                   time.perf_counter(), receive_seconds))
        except asyncio.QueueFull:
            self.reject(link, "queue_full")

    def authenticate(self, device, public, wire, received_at):
        packet = parse_packet(wire)
        if (not packet or not packet["valid"] or packet["device_id"] != device or
                len(packet["encrypted_data"]) != 32 or len(packet["signature"]) != 3309 or
                wire[-1] != 1 or any(wire[OFF_ENC + 32:OFF_ENC + 64])):
            return "invalid_packet", None
        seq = packet["seq_number"]
        try:
            if seq <= self.store.last_sequence(device):
                return "replay", None
        except sqlite3.Error:
            LOG.exception("Replay lookup failed")
            return "storage_error", None
        header = wire[:12]
        ct, encrypted = packet["ciphertext"], packet["encrypted_data"]
        try:
            with DSA_VERIFY_LOCK:
                verified = ML_DSA_65.verify(public, header + ct + encrypted, packet["signature"])
            if not verified:
                return "signature_error", None
            shared = ML_KEM_768.decaps(self.store.private, ct)
            key, nonce = derive_aead(shared, device, seq)
            plain = ChaCha20Poly1305(key).decrypt(nonce, encrypted, header)
        except InvalidTag:
            return "aead_error", None
        except Exception:
            LOG.exception("Cryptographic validation failed")
            return "crypto_error", None
        sensor = {"heart_rate": int.from_bytes(plain[:2], "big"),
                  "spo2": int.from_bytes(plain[2:4], "big"),
                  "raw_ir": int.from_bytes(plain[4:7], "big"),
                  "synthetic": bool(plain[7]), "interval": plain[8]}
        return None, (seq, packet["timestamp"], received_at, sensor)

    async def process(self, link):
        while (item := await link.queue.get()) is not None:
            if link.closed:
                break
            wire, received_at, queued_at, receive_seconds = item
            device = link.device
            async with self.slots:
                if link.closed:
                    break
                start = time.perf_counter()
                error, reading = await asyncio.to_thread(
                    self.authenticate, device, link.public, wire, received_at)
                if error:
                    self.reject(link, error)
                    continue
                owner = self.owners.get(device)
                if owner is not None and owner is not link:
                    self.reject(link, "duplicate_link")
                    continue
                self.owners[device] = link
                seq, timestamp, received_at, sensor = reading
                commit_start = time.perf_counter()
                try:
                    committed = await asyncio.to_thread(
                        self.store.commit, device, seq, timestamp, received_at, sensor)
                except sqlite3.Error:
                    LOG.exception("Durable acceptance failed for device %s", device)
                    self.reject(link, "storage_error")
                    if not link.authenticated:
                        self.owners.pop(device, None)
                    continue
                if not committed:
                    self.reject(link, "replay")
                    if not link.authenticated:
                        self.owners.pop(device, None)
                    continue
                link.authenticated = True
                data = self.devices.setdefault(device, {})
                data.update(sequence=seq, sensor=sensor, last_received=received_at,
                            accepted=data.get("accepted", 0) + 1)
                self.stats["accepted"] += 1
                LOG.info("Accepted device=%s seq=%s rx_ms=%.1f queue_ms=%.1f verify_ms=%.1f commit_ms=%.1f",
                         device, seq, receive_seconds * 1000, (start - queued_at) * 1000,
                         (commit_start - start) * 1000, (time.perf_counter() - commit_start) * 1000)

    async def send_key(self, client):
        payload = min(client.mtu_size - 6, 241)
        if payload < 17:
            raise ValueError("Unsupported server-key MTU")
        self.message_id = (self.message_id + 1) & 255
        mid = self.message_id
        public = self.store.public
        total = (len(public) + payload - 1) // payload
        for index in range(total):
            offset = index * payload
            await client.write_gatt_char(RX_CHAR_UUID, bytes((mid, index, total)) +
                                         public[offset:offset + payload], response=True)

    async def connect(self, device):
        address = device.address
        link = self.links[address] = Link(address)
        disconnected = asyncio.Event()
        worker = asyncio.create_task(self.process(link))
        def on_disconnect(_):
            disconnected.set()
            link.connected = False
            link.provisioned.set()

        client = BleakClient(device, disconnected_callback=on_disconnect)

        def notify(_, frame):
            link.mtu = client.mtu_size
            self.receive(link, frame)

        try:
            async with asyncio.timeout(30):
                await client.connect()
                link.connected = True
                link.mtu = client.mtu_size
                if link.mtu < 24:
                    self.stats["unsupported_mtu"] += 1
                    link.status = "ATT MTU below 24 · report transport unavailable"
                    LOG.warning("%s negotiated ATT MTU %s, minimum is 24", address, link.mtu)
                else:
                    link.status = "Awaiting watch provisioning confirmation"
                await client.start_notify(TX_CHAR_UUID, notify)
                await self.send_key(client)
            try:
                async with asyncio.timeout(10):
                    await link.provisioned.wait()
            except TimeoutError:
                if not disconnected.is_set() and link.status == "Awaiting watch provisioning confirmation":
                    self.stats["provisioning_timeout"] += 1
                    link.status = "No watch confirmation. Check the pinned server key and UART."
            await disconnected.wait()
        except Exception:
            self.stats["link_error"] += 1
            LOG.exception("BLE link failed: %s", address)
        finally:
            link.connected = False
            link.closed = True
            if link.expiry:
                link.expiry.cancel()
            while not link.queue.empty():
                link.queue.get_nowait()
                self.reject(link, "disconnect_drop")
            link.queue.put_nowait(None)
            try:
                await worker
            finally:
                if self.owners.get(link.device) is link:
                    self.owners.pop(link.device)
                try:
                    async with asyncio.timeout(5):
                        await client.disconnect()
                except Exception:
                    LOG.warning("BLE cleanup failed: %s", address, exc_info=True)
                finally:
                    self.links.pop(address, None)

    async def run(self):
        tasks = {}
        backoff = {}
        try:
            while True:
                now = time.monotonic()
                for address, task in tuple(tasks.items()):
                    if task.done():
                        try:
                            await task
                        except Exception:
                            self.stats["link_error"] += 1
                            LOG.exception("BLE task failed: %s", address)
                        del tasks[address]
                        backoff[address] = now + 5
                backoff = {address: until for address, until in backoff.items() if until > now}
                if len(tasks) < self.max_links:
                    try:
                        found = await BleakScanner.discover(timeout=4, return_adv=True)
                    except Exception:
                        self.stats["scan_error"] += 1
                        LOG.exception("BLE scan failed")
                        found = {}
                    for address, (device, advert) in found.items():
                        if len(tasks) >= self.max_links:
                            break
                        if address in tasks or address in backoff:
                            continue
                        if (SERVICE_UUID in [uuid.lower() for uuid in advert.service_uuids] or
                                (advert.local_name or device.name) == DEVICE_NAME):
                            tasks[address] = asyncio.create_task(self.connect(device))
                await asyncio.sleep(2)
        finally:
            for task in tasks.values():
                task.cancel()
            await asyncio.gather(*tasks.values(), return_exceptions=True)

    async def snapshot(self):
        devices = []
        active = 0
        for device in sorted(self.store.enrolled):
            link = self.owners.get(device) or next(
                (candidate for candidate in self.links.values() if candidate.device == device
                 and not candidate.closed), None)
            if link and link.closed:
                link = None
            info = self.devices.get(device, {})
            received = info.get("last_received")
            age = None if not received else max(0, int(
                (datetime.now(timezone.utc) - datetime.fromisoformat(received)).total_seconds()))
            interval = (info.get("sensor") or {}).get("interval") or (link.interval if link else None)
            fresh_seconds = 2 * (interval or 15)
            authenticated = bool(link and link.authenticated)
            active += authenticated and age is not None and age <= fresh_seconds and link.sensor_valid is not False
            devices.append({"id": device, "enrolled": True, "address": link.address if link else None,
                            "authenticated": authenticated, "fresh_seconds": fresh_seconds,
                            "interval": interval, "mtu": link.mtu if link else None,
                            "provisioning": link.status if link else None,
                            "sensor_valid": link.sensor_valid if link else None,
                            "synthetic": link.synthetic if link else None,
                            "sample_age_seconds": age, "accepted": 0, "rejected": 0, **info})
        return {"mode": "Independent push", "connections": sum(link.connected for link in self.links.values()),
                "active": active, "totals": dict(self.stats), "devices": devices,
                "unidentified": [{"address": link.address, "status": link.status}
                                 for link in self.links.values() if not link.closed and link.device is None]}

    async def history(self, device, before):
        return await asyncio.to_thread(self.store.page, device, before)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--state", type=Path, required=True)
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--init-state", action="store_true")
    actions.add_argument("--enroll", nargs=2, metavar=("DEVICE", "SHA256"))
    parser.add_argument("--dashboard", action="store_true")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--max-links", type=int, choices=range(1, 17), default=8, metavar="1..16")
    args = parser.parse_args()
    try:
        if args.init_state:
            Store.initialize(args.state)
            return
        store = Store(args.state)
        if args.enroll:
            device, fingerprint = args.enroll
            store.enroll(int(device, 0), fingerprint)
            return

        async def run():
            gateway = Gateway(store, max_links=args.max_links)
            context = (serve_dashboard(gateway.snapshot, port=args.port, history=gateway.history)
                       if args.dashboard else nullcontext())
            with context:
                await gateway.run()

        asyncio.run(run())
    except KeyboardInterrupt:
        pass
    except (ValueError, OSError, sqlite3.Error) as error:
        parser.exit(1, f"Gateway state or startup failure: {error}\n")


if __name__ == "__main__":
    main()
