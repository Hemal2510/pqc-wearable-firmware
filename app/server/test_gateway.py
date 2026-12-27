"""Gateway behavior with real wire authentication and simulated BLE links."""
import asyncio
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import tempfile
import threading
import time
import unittest
from urllib.request import urlopen
from unittest.mock import patch

from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from dilithium_py.ml_dsa import ML_DSA_65
from kyber_py.ml_kem import ML_KEM_768

from dashboard import serve_dashboard
from gateway import DSA_VERIFY_LOCK, Gateway, Link, Store
from server import OFF_SIG, derive_aead


def report(server_key, signing_key, device, sequence, bad_tag=False):
    shared, ct = ML_KEM_768.encaps(server_key)
    key, nonce = derive_aead(shared, device, sequence)
    header = struct.pack("<III", device, sequence, 1000 * sequence)
    plain = bytes([0, 78, 0, 98, 0, 200, 50, 1, 2]).ljust(16, b"\0")
    encrypted = ChaCha20Poly1305(key).encrypt(nonce, plain, header)
    if bad_tag:
        encrypted = encrypted[:-1] + bytes([encrypted[-1] ^ 1])
    with DSA_VERIFY_LOCK:
        signature = ML_DSA_65.sign(signing_key, header + ct + encrypted)
    return struct.pack("<12s1088sH64sH3309sH?", header, ct, len(ct),
                       encrypted, len(encrypted), signature, len(signature), True)


def fragments(message, mid=1, size=241):
    total = (len(message) + size - 1) // size
    return [bytes((mid, index, total)) + message[index * size:(index + 1) * size]
            for index in range(total)]


class FakeClient:
    mtu_size = 247

    def __init__(self):
        self.frames = []

    async def write_gatt_char(self, uuid, data, response):
        self.frames.append(data)
        await asyncio.sleep(0)


class GatewayTests(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "gateway.sqlite3"
        self.store = Store.initialize(self.path)
        self.keys = {device: ML_DSA_65.key_derive(bytes([device]) * 32)
                     for device in range(1, 6)}
        for device, (public, _) in self.keys.items():
            self.store.enroll(device, hashlib.sha256(public).hexdigest())
        self.gateway = Gateway(Store(self.path))
        self.started = []

    async def asyncSetUp(self):
        asyncio.get_running_loop().slow_callback_duration = 2

    async def asyncTearDown(self):
        for link, worker in self.started:
            if link.expiry:
                link.expiry.cancel()
            if not worker.done():
                await link.queue.put(None)
                await worker

    def link(self, device, address=None, start=True):
        link = Link(address or str(device))
        link.mtu = 247
        self.gateway.links[link.address] = link
        public, _ = self.keys[device]
        self.gateway.dispatch(link, b"DPK\0" + struct.pack("<I", device) + public)
        if start:
            self.started.append((link, asyncio.create_task(self.gateway.process(link))))
        return link

    def wire(self, device, number, **kwargs):
        return report(self.store.public, self.keys[device][1], device, number, **kwargs)

    async def wait_for(self, key, value):
        async with asyncio.timeout(4):
            while self.gateway.stats[key] < value:
                await asyncio.sleep(0.005)

    async def test_five_synchronized_rounds_with_interleaved_fragments(self):
        links = [self.link(device) for device in self.keys]
        for sequence in range(1, 6):
            frames = [fragments(self.wire(device, sequence), mid=sequence) for device in self.keys]
            start = time.perf_counter()
            for group in zip(*frames, strict=True):
                for link, frame in zip(links, group, strict=True):
                    self.gateway.receive(link, frame)
            await self.wait_for("accepted", 5 * sequence)
            self.assertLess(time.perf_counter() - start, 4)
        snapshot = await self.gateway.snapshot()
        self.assertEqual(snapshot["active"], 5)
        self.assertEqual(snapshot["totals"], {"accepted": 25})
        self.assertTrue(all(self.store.last_sequence(d) == 5 for d in self.keys))

    async def test_staggered_reports_and_no_contact(self):
        first, second = self.link(1), self.link(2)
        self.gateway.dispatch(second, b"WST1" + struct.pack("<BBH", 0, 0, 15))
        for sequence in (1, 2, 3):
            self.gateway.dispatch(first, self.wire(1, sequence))
            await self.wait_for("accepted", sequence)
        self.assertEqual(self.store.last_sequence(2), 0)
        self.assertFalse((await self.gateway.snapshot())["devices"][1]["sensor_valid"])
        self.gateway.dispatch(second, b"WST1" + struct.pack("<BBH", 1, 0, 15))
        self.gateway.dispatch(second, self.wire(2, 1))
        await self.wait_for("accepted", 4)

    async def test_provisioning_ids_are_stable_during_concurrent_writes(self):
        clients = [FakeClient() for _ in range(5)]
        await asyncio.gather(*(self.gateway.send_key(client) for client in clients))
        ids = {client.frames[0][0] for client in clients}
        self.assertEqual(len(ids), 5)
        for client in clients:
            self.assertEqual(len({frame[0] for frame in client.frames}), 1)
            self.assertEqual(b"".join(frame[3:] for frame in client.frames), self.store.public)

    async def test_invalid_signatures_tags_and_replays_do_not_advance(self):
        link = self.link(1)
        legitimate = self.wire(1, 1)
        modified = bytearray(self.wire(1, 20))
        modified[OFF_SIG] ^= 1
        self.gateway.dispatch(link, legitimate)
        await self.wait_for("accepted", 1)
        self.gateway.dispatch(link, bytes(modified))
        self.gateway.dispatch(link, self.wire(1, 21, bad_tag=True))
        await self.wait_for("signature_error", 1)
        await self.wait_for("aead_error", 1)
        self.gateway.dispatch(link, legitimate)
        await self.wait_for("replay", 1)
        self.assertEqual(self.store.last_sequence(1), 1)
        self.assertEqual(len(self.store.page(1, 2**32)["readings"]), 1)

    async def test_reboot_reconnect_and_server_restart_preserve_counter(self):
        first, second = self.link(1), self.link(2)
        self.gateway.dispatch(first, self.wire(1, 41))
        await self.wait_for("accepted", 1)
        first.closed = True
        self.gateway.owners.pop(1)
        self.gateway.dispatch(second, self.wire(2, 1))
        reconnect = self.link(1, address="new-address")
        self.gateway.dispatch(reconnect, self.wire(1, 42))
        await self.wait_for("accepted", 3)
        old_gateway = self.gateway
        self.gateway = Gateway(Store(self.path))
        with self.assertNoLogs("gateway", level="ERROR"):
            new_link = self.link(1)
            self.gateway.dispatch(new_link, self.wire(1, 42))
            await self.wait_for("replay", 1)
            self.gateway.dispatch(new_link, self.wire(1, 44))
            await self.wait_for("accepted", 1)
        self.assertEqual(old_gateway.stats["accepted"], 3)
        self.assertEqual(self.store.last_sequence(1), 44)
        self.assertEqual(self.store.last_sequence(2), 1)

    async def test_copied_announcement_cannot_displace_authenticated_link(self):
        legitimate = self.link(1)
        self.gateway.dispatch(legitimate, self.wire(1, 1))
        await self.wait_for("accepted", 1)
        duplicate = self.link(1, "duplicate")
        self.gateway.dispatch(duplicate, self.wire(1, 2))
        await self.wait_for("duplicate_link", 1)
        self.assertEqual(self.store.last_sequence(1), 1)
        self.assertIs(self.gateway.owners[1], legitimate)
        public, _ = self.keys[2]
        impostor = Link("impostor")
        self.gateway.dispatch(impostor, b"DPK\0" + struct.pack("<I", 1) + public)
        self.gateway.dispatch(impostor, b"DPK\0" + struct.pack("<I", 99) + public)
        self.assertIsNone(impostor.device)
        self.assertEqual(self.gateway.stats["enrollment"], 2)
        with self.assertRaises(ValueError):
            self.store.enroll(1, "ab" * 32)
        with self.assertRaises(sqlite3.IntegrityError):
            self.store.enroll(99, hashlib.sha256(public).hexdigest())

    async def test_queue_saturation_fairness_and_responsive_event_loop(self):
        self.gateway.slots = asyncio.Semaphore(1)
        first, second = self.link(1), self.link(2)
        started, release = threading.Event(), threading.Event()
        authenticate = self.gateway.authenticate
        order = []

        def stall(device, *args):
            order.append(device)
            if len(order) == 1:
                started.set()
                release.wait(3)
            return authenticate(device, *args)

        frames = [self.wire(1, sequence) for sequence in range(1, 5)]
        with patch.object(self.gateway, "authenticate", side_effect=stall):
            self.gateway.dispatch(first, frames[0])
            try:
                self.assertTrue(await asyncio.to_thread(started.wait, 2))
                self.gateway.dispatch(second, self.wire(2, 1))
                for wire in frames[1:]:
                    self.gateway.dispatch(first, wire)
                self.assertEqual(self.gateway.stats["queue_full"], 1)
                self.assertEqual((await self.gateway.snapshot())["active"], 0)
                await asyncio.sleep(0)
            finally:
                release.set()
            await self.wait_for("accepted", 4)
        self.assertEqual(order, [1, 2, 1, 1])

    async def test_mtu_incomplete_malformed_and_stale_fragments(self):
        link = self.link(1)
        packet = self.wire(1, 1)
        link.mtu = 23
        self.gateway.dispatch(link, packet)
        self.assertEqual(self.gateway.stats["unsupported_mtu"], 1)
        link.mtu = 247
        frames = fragments(packet)
        with patch("gateway.MESSAGE_TIMEOUT", 0.01):
            self.gateway.receive(link, frames[0])
            await self.wait_for("incomplete", 1)
        self.gateway.receive(link, frames[1])
        self.gateway.receive(link, bytes((1, 0, 0, 1)))
        self.assertEqual(self.gateway.stats["fragment_sequence"], 1)
        self.assertEqual(self.gateway.stats["fragment_index"], 1)
        for frame in frames:
            self.gateway.receive(link, frame)
        await self.wait_for("accepted", 1)

    async def test_insert_failure_rolls_back_counter_and_dashboard(self):
        link = self.link(1)
        with closing(self.store.connect()) as db, db:
            db.executescript("""
                CREATE TRIGGER block_insert BEFORE INSERT ON readings
                BEGIN SELECT RAISE(ABORT, 'injected write failure'); END;
            """)
        wire = self.wire(1, 9)
        with self.assertLogs("gateway", level="ERROR"):
            self.gateway.dispatch(link, wire)
            await self.wait_for("storage_error", 1)
        self.assertEqual(self.store.last_sequence(1), 0)
        self.assertFalse((await self.gateway.snapshot())["devices"][0]["authenticated"])
        with closing(self.store.connect()) as db, db:
            db.execute("DROP TRIGGER block_insert")
        self.gateway.dispatch(link, wire)
        await self.wait_for("accepted", 1)
        self.assertEqual(self.store.last_sequence(1), 9)

    async def test_out_of_order_and_unavailable_established_state(self):
        link = self.link(1)
        self.gateway.dispatch(link, self.wire(1, 2))
        self.gateway.dispatch(link, self.wire(1, 1))
        await self.wait_for("replay", 1)
        self.assertEqual(self.store.last_sequence(1), 2)
        absent = self.path.with_name("missing.sqlite3")
        with self.assertRaises(sqlite3.Error):
            Store(absent)
        self.assertFalse(absent.exists())
        corrupt = self.path.with_name("corrupt.sqlite3")
        corrupt.write_bytes(b"not a sqlite database")
        with self.assertRaises(sqlite3.Error):
            Store(corrupt)
        with self.assertRaises(FileExistsError):
            Store.initialize(self.path)

    async def test_loopback_status_and_history_after_commit(self):
        link = self.link(1)
        self.gateway.dispatch(link, self.wire(1, 1))
        await self.wait_for("accepted", 1)

        def fetch(port, path):
            with urlopen(f"http://127.0.0.1:{port}{path}", timeout=3) as response:
                return response.read()

        with serve_dashboard(self.gateway.snapshot, port=0, history=self.gateway.history) as port:
            html = await asyncio.to_thread(fetch, port, "/")
            summary = json.loads(await asyncio.to_thread(fetch, port, "/api/status"))
            history = json.loads(await asyncio.to_thread(fetch, port, "/api/history?device=1"))
        self.assertIn(b"PQC Wearable Monitor", html)
        self.assertEqual(summary["totals"]["accepted"], 1)
        self.assertEqual(history["readings"][0]["sequence"], 1)
        self.assertEqual(history["readings"][0]["synthetic"], 1)
    async def test_disconnect_callback_keeps_the_other_link_live(self):
        from types import SimpleNamespace

        clients = {}
        switched = asyncio.Event()

        class MockClient(FakeClient):
            def __init__(self, device, disconnected_callback):
                super().__init__()
                self.address = device.address
                self.disconnected_callback = disconnected_callback
                clients[self.address] = self

            async def connect(self):
                pass

            async def start_notify(self, uuid, handler):
                self.notify = handler
                switched.set()

            async def disconnect(self):
                self.disconnected_callback(self)

        async def attach(address):
            switched.clear()
            task = asyncio.create_task(self.gateway.connect(SimpleNamespace(address=address)))
            await asyncio.wait_for(switched.wait(), 2)
            return task

        def emit(client, message, mid):
            for frame in fragments(message, mid):
                client.notify(None, frame)

        with patch("gateway.BleakClient", MockClient):
            tasks = []
            try:
                tasks.append(await attach("a"))
                tasks.append(await attach("b"))
                first, second = clients["a"], clients["b"]
                for device, client in ((1, first), (2, second)):
                    emit(client, b"DPK\0" + struct.pack("<I", device) + self.keys[device][0], 1)
                    emit(client, self.wire(device, 1), 2)
                await self.wait_for("accepted", 2)

                # Leave a partial report on A and close its connection during the transfer.
                first.notify(None, fragments(self.wire(1, 2), 3)[0])
                await first.disconnect()
                await asyncio.wait_for(tasks[0], 2)
                self.assertFalse((await self.gateway.snapshot())["devices"][0]["address"])
                emit(second, self.wire(2, 2), 3)
                await self.wait_for("accepted", 3)

                tasks.append(await attach("a"))
                replacement = clients["a"]
                emit(first, self.wire(1, 3), 4)
                emit(replacement, b"DPK\0" + struct.pack("<I", 1) + self.keys[1][0], 1)
                emit(replacement, self.wire(1, 4), 2)
                await self.wait_for("accepted", 4)
                self.assertEqual(self.store.last_sequence(1), 4)
                self.assertIs(self.gateway.owners[2], self.gateway.links["b"])
            finally:
                for task in tasks:
                    if not task.done():
                        task.cancel()
                await asyncio.gather(*tasks, return_exceptions=True)
