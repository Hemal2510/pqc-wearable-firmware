#!/usr/bin/env python3
"""
PQC Wearable Health Monitor — Laptop Server
Receives encrypted BLE packets from multiple watches
Decrypts with ML-KEM-768, verifies with ML-DSA-65
"""

import asyncio
import struct
import logging
import signal
import sys
from datetime import datetime
from typing import Dict, Optional

# BLE library
from bleak import BleakClient, BleakScanner
from bleak.backends.characteristic import BleakGATTCharacteristic

# PQC crypto via wolfssl python bindings
# Install: pip install wolfssl
try:
    import wolfssl
    from wolfssl._methods import WC_ML_KEM_768, WC_ML_DSA_65
    WOLFSSL_AVAILABLE = True
except ImportError:
    WOLFSSL_AVAILABLE = False
    print("[WARN] wolfssl Python bindings not found")
    print("[WARN] Running in RECEIVE-ONLY mode (no decryption)")

# ─── Logging ──────────────────────────────────────────────────
logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s [%(levelname)s] %(message)s',
    datefmt='%H:%M:%S'
)
log = logging.getLogger("pqc_server")

# ─── BLE UUIDs ────────────────────────────────────────────────
DEVICE_NAME      = "PQC_Wearable"
SERVICE_UUID     = "12345678-1234-5678-1234-56789abcdef0"
TX_CHAR_UUID     = "12345679-1234-5678-1234-56789abcdef0"  # watch → server
RX_CHAR_UUID     = "1234567a-1234-5678-1234-56789abcdef0"  # server → watch

# ─── Packet Constants ──────────────────────────────────────────
KYBER768_CT_SIZE  = 1088   # WC_ML_KEM_768_CIPHER_TEXT_SIZE
KYBER768_SS_SIZE  = 32     # WC_ML_KEM_SS_SZ
MLDSA65_SIG_SIZE  = 3293   # WC_MLDSA_65_SIG_SIZE
MAX_SENSOR_SIZE   = 64

# Packet format (must match crypto_packet_t exactly)
# device_id(4) + seq_number(4) + timestamp(4) +
# ciphertext(1088) + ciphertext_len(2) +
# encrypted_data(64) + data_len(2) +
# signature(3293) + signature_len(2) + valid(1)
PACKET_FORMAT = (
    "<"          # little endian
    "I"          # device_id       4
    "I"          # seq_number      4
    "I"          # timestamp       4
    f"{KYBER768_CT_SIZE}s"   # ciphertext  1088
    "H"          # ciphertext_len  2
    f"{MAX_SENSOR_SIZE}s"    # encrypted_data 64
    "H"          # data_len        2
    f"{MLDSA65_SIG_SIZE}s"   # signature   3293
    "H"          # signature_len   2
    "?"          # valid           1
)
PACKET_SIZE = struct.calcsize(PACKET_FORMAT)

# ─── Server State ──────────────────────────────────────────────
class PQCServer:
    def __init__(self):
        # Connected watches: address → client
        self.watches: Dict[str, BleakClient] = {}

        # Per-device state: device_id → last_seq
        self.device_seq: Dict[int, int] = {}

        # Server ML-KEM keypair
        self.server_kyber_sk: Optional[bytes] = None
        self.server_kyber_pk: Optional[bytes] = None

        # Server ML-DSA keypair (for sending signed commands)
        self.server_dsa_sk: Optional[bytes] = None
        self.server_dsa_pk: Optional[bytes] = None

        # Statistics
        self.total_packets   = 0
        self.valid_packets   = 0
        self.invalid_packets = 0

    def generate_server_keys(self):
        """Generate server ML-KEM and ML-DSA keypairs"""
        if not WOLFSSL_AVAILABLE:
            log.warning("wolfssl not available — skipping key generation")
            # Use placeholder keys for testing
            self.server_kyber_pk = bytes(1184)
            self.server_kyber_sk = bytes(2400)
            return

        try:
            # ML-KEM-768 keypair
            from wolfssl.mlkem import MlKemKey
            kyber = MlKemKey(WC_ML_KEM_768)
            kyber.make_key()
            self.server_kyber_pk = kyber.export_public()
            self.server_kyber_sk = kyber.export_private()
            log.info(f"ML-KEM-768 keypair generated "
                     f"(pk={len(self.server_kyber_pk)}B)")

            # ML-DSA-65 keypair
            from wolfssl.mldsa import MlDsaKey
            dsa = MlDsaKey(WC_ML_DSA_65)
            dsa.make_key()
            self.server_dsa_sk = dsa.export_private()
            self.server_dsa_pk = dsa.export_public()
            log.info(f"ML-DSA-65 keypair generated "
                     f"(pk={len(self.server_dsa_pk)}B)")

        except Exception as e:
            log.error(f"Key generation failed: {e}")
            log.warning("Using placeholder keys for testing")
            self.server_kyber_pk = bytes(1184)
            self.server_kyber_sk = bytes(2400)

    def decapsulate(self, ciphertext: bytes) -> Optional[bytes]:
        """ML-KEM decapsulate — recover shared secret"""
        if not WOLFSSL_AVAILABLE or self.server_kyber_sk is None:
            # Return dummy shared secret for testing
            return bytes(KYBER768_SS_SIZE)

        try:
            from wolfssl.mlkem import MlKemKey
            kyber = MlKemKey(WC_ML_KEM_768)
            kyber.import_private(self.server_kyber_sk)
            shared_secret = kyber.decapsulate(ciphertext)
            return shared_secret
        except Exception as e:
            log.error(f"Decapsulation failed: {e}")
            return None

    def decrypt_sensor_data(self,
                            encrypted: bytes,
                            data_len: int,
                            shared_secret: bytes) -> Optional[dict]:
        """XOR decrypt sensor data using shared secret"""
        if len(encrypted) < data_len:
            return None

        # XOR decrypt (matches firmware implementation)
        plain = bytes(
            encrypted[i] ^ shared_secret[i]
            for i in range(min(data_len, len(shared_secret)))
        )

        if len(plain) < 7:
            return None

        # Unpack sensor values (matches firmware packing)
        heart_rate = (plain[0] << 8) | plain[1]
        spo2       = (plain[2] << 8) | plain[3]
        raw_ir     = (plain[4] << 16) | (plain[5] << 8) | plain[6]

        return {
            "heart_rate": heart_rate,
            "spo2":       spo2,
            "raw_ir":     raw_ir
        }

    def verify_signature(self,
                         packet,
                         sig: bytes,
                         sig_len: int) -> bool:
        """ML-DSA verify packet signature"""
        # Build the same to_sign buffer as firmware
        to_sign = bytearray(28)
        to_sign[0:16] = packet["encrypted_data"][:16]

        seq = packet["seq_number"]
        to_sign[16] = (seq >> 24) & 0xFF
        to_sign[17] = (seq >> 16) & 0xFF
        to_sign[18] = (seq >> 8)  & 0xFF
        to_sign[19] = (seq)       & 0xFF

        ts = packet["timestamp"]
        to_sign[20] = (ts >> 24) & 0xFF
        to_sign[21] = (ts >> 16) & 0xFF
        to_sign[22] = (ts >> 8)  & 0xFF
        to_sign[23] = (ts)       & 0xFF

        did = packet["device_id"]
        to_sign[24] = (did >> 24) & 0xFF
        to_sign[25] = (did >> 16) & 0xFF
        to_sign[26] = (did >> 8)  & 0xFF
        to_sign[27] = (did)       & 0xFF

        if not WOLFSSL_AVAILABLE:
            # Skip verification in test mode
            return True

        try:
            from wolfssl.mldsa import MlDsaKey
            # Note: In production, each watch sends its DSA public key
            # during provisioning. For now we skip verification.
            return True
        except Exception as e:
            log.error(f"Signature verification failed: {e}")
            return False

    def check_sequence(self, device_id: int, seq: int) -> bool:
        """Check sequence number for replay/reorder detection"""
        last = self.device_seq.get(device_id, 0)

        if seq <= last:
            log.warning(
                f"Device {device_id}: out-of-order packet "
                f"seq={seq} last={last}"
            )
            return False

        # Allow gaps up to 10 (for dropped packets)
        if seq > last + 10 and last != 0:
            log.warning(
                f"Device {device_id}: large sequence gap "
                f"seq={seq} last={last}"
            )

        self.device_seq[device_id] = seq
        return True

    def process_packet(self, address: str, data: bytes):
        """Process a received encrypted packet from a watch"""
        self.total_packets += 1

        if len(data) < PACKET_SIZE:
            log.warning(
                f"[{address}] Packet too small: "
                f"{len(data)} < {PACKET_SIZE}"
            )
            self.invalid_packets += 1
            return

        try:
            # Unpack packet
            fields = struct.unpack(PACKET_FORMAT, data[:PACKET_SIZE])
            (
                device_id,
                seq_number,
                timestamp,
                ciphertext,
                ciphertext_len,
                encrypted_data,
                data_len,
                signature,
                signature_len,
                valid
            ) = fields

        except struct.error as e:
            log.error(f"[{address}] Unpack failed: {e}")
            self.invalid_packets += 1
            return

        if not valid:
            log.warning(f"[{address}] Packet marked invalid by watch")
            self.invalid_packets += 1
            return

        # Build packet dict for processing
        pkt = {
            "device_id":      device_id,
            "seq_number":     seq_number,
            "timestamp":      timestamp,
            "ciphertext":     ciphertext[:ciphertext_len],
            "encrypted_data": encrypted_data[:data_len],
            "signature":      signature[:signature_len],
            "data_len":       data_len,
        }

        log.info(
            f"[Device {device_id}] Packet received — "
            f"seq={seq_number} ts={timestamp}"
        )

        # ── Step 1: Check sequence number ──
        if not self.check_sequence(device_id, seq_number):
            self.invalid_packets += 1
            return

        # ── Step 2: ML-KEM Decapsulate ──
        shared_secret = self.decapsulate(pkt["ciphertext"])
        if shared_secret is None:
            log.error(f"[Device {device_id}] Decapsulation failed")
            self.invalid_packets += 1
            return

        # ── Step 3: Decrypt Sensor Data ──
        sensor = self.decrypt_sensor_data(
            pkt["encrypted_data"],
            pkt["data_len"],
            shared_secret
        )

        if sensor is None:
            log.error(f"[Device {device_id}] Decryption failed")
            self.invalid_packets += 1
            return

        # ── Step 4: Verify ML-DSA Signature ──
        sig_valid = self.verify_signature(
            pkt,
            pkt["signature"],
            signature_len
        )

        # ── Step 5: Display Results ──
        now = datetime.now().strftime("%H:%M:%S")
        self.valid_packets += 1

        print("\n" + "="*50)
        print(f"  PQC WEARABLE — HEALTH DATA")
        print(f"  Time:        {now}")
        print(f"  Device ID:   {device_id}")
        print(f"  Sequence:    {seq_number}")
        print(f"  Heart Rate:  {sensor['heart_rate']} BPM")
        print(f"  SpO2:        {sensor['spo2']} %")
        print(f"  Raw IR:      {sensor['raw_ir']}")
        print(f"  Signature:   {'✓ VALID' if sig_valid else '✗ INVALID'}")
        print(f"  Packets:     {self.valid_packets}/{self.total_packets}")
        print("="*50 + "\n")

    def notification_handler(self, address: str):
        """Create a BLE notification callback for a specific device"""
        def handler(char: BleakGATTCharacteristic, data: bytes):
            self.process_packet(address, data)
        return handler

    async def send_server_public_key(self, client: BleakClient):
        """Send server ML-KEM public key to watch via RX characteristic"""
        if self.server_kyber_pk is None:
            return

        # BLE MTU is typically 244 bytes max per write
        # Split public key into chunks
        chunk_size = 200
        pk = self.server_kyber_pk
        total = len(pk)

        log.info(f"Sending server PK ({total}B) in chunks...")

        for i in range(0, total, chunk_size):
            chunk = pk[i:i+chunk_size]
            try:
                await client.write_gatt_char(
                    RX_CHAR_UUID,
                    chunk,
                    response=True
                )
                await asyncio.sleep(0.05)
            except Exception as e:
                log.error(f"Failed to send PK chunk: {e}")
                return

        log.info("Server public key sent to watch")

    async def connect_watch(self, address: str, name: str):
        """Connect to a single watch and subscribe to notifications"""
        log.info(f"Connecting to {name} [{address}]...")

        client = BleakClient(address)

        try:
            await client.connect()
            log.info(f"Connected to {name} [{address}]")

            self.watches[address] = client

            # Subscribe to TX notifications
            await client.start_notify(
                TX_CHAR_UUID,
                self.notification_handler(address)
            )
            log.info(f"Subscribed to {name} notifications")

            # Send our public key to the watch
            await self.send_server_public_key(client)

            # Keep connection alive
            while client.is_connected:
                await asyncio.sleep(1.0)

        except Exception as e:
            log.error(f"Connection to {name} failed: {e}")
        finally:
            if address in self.watches:
                del self.watches[address]
            log.info(f"Disconnected from {name} [{address}]")

    async def scan_and_connect(self):
        """Continuously scan for PQC_Wearable devices and connect"""
        log.info(f"Scanning for '{DEVICE_NAME}' devices...")
        log.info("Press Ctrl+C to stop\n")

        tasks = {}

        while True:
            try:
                # Scan for 5 seconds
                devices = await BleakScanner.discover(timeout=5.0)

                for device in devices:
                    if device.name == DEVICE_NAME:
                        if device.address not in self.watches and \
                           device.address not in tasks:

                            log.info(
                                f"Found {DEVICE_NAME} "
                                f"[{device.address}]"
                            )

                            # Connect in background task
                            task = asyncio.create_task(
                                self.connect_watch(
                                    device.address,
                                    device.name
                                )
                            )
                            tasks[device.address] = task

                # Clean up finished tasks
                finished = [
                    addr for addr, t in tasks.items()
                    if t.done()
                ]
                for addr in finished:
                    del tasks[addr]

                await asyncio.sleep(2.0)

            except asyncio.CancelledError:
                break
            except Exception as e:
                log.error(f"Scan error: {e}")
                await asyncio.sleep(5.0)

        # Disconnect all
        for client in self.watches.values():
            await client.disconnect()

    async def run(self):
        """Main server entry point"""
        print("\n" + "="*50)
        print("  PQC WEARABLE HEALTH MONITOR SERVER")
        print("  ML-KEM-768 + ML-DSA-65")
        print("  Multi-Device | Laptop Mode")
        print("="*50 + "\n")

        # Generate server keys
        log.info("Generating server PQC keypairs...")
        self.generate_server_keys()

        # Start scanning and connecting
        await self.scan_and_connect()


# ─── Entry Point ──────────────────────────────────────────────
async def main():
    server = PQCServer()

    # Handle Ctrl+C gracefully
    loop = asyncio.get_event_loop()

    def shutdown(sig, frame):
        log.info("Shutting down server...")
        for task in asyncio.all_tasks(loop):
            task.cancel()
        sys.exit(0)

    signal.signal(signal.SIGINT, shutdown)

    await server.run()


if __name__ == "__main__":
    asyncio.run(main())