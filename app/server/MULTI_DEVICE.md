# Two-wearable prototype

The application and network-core images are built together. Both boards use the same image. The 32-bit device ID on the wire is derived from Nordic hardware identity. A collision requires explicit resolution, since enrollment refuses to bind a second signing key to an occupied ID. The report size is unchanged. The server sends an `RPT1` request with a 32-bit little-endian token, and the firmware returns that token in bytes 7–10 of the encrypted report payload. Use the new server with the new image on both boards. For a previously flashed push image, `--legacy-push` restores the previous server behavior.

## Build and test

From the repository root in an nRF Connect SDK 2.9.3 toolchain terminal on Windows:

```powershell
$env:PQC_WOLFSSL_DIR = 'D:/pqc-wearable-firmware/wolfssl'
west build --sysbuild -p always -b nrf5340dk/nrf5340/cpuapp -d build app
py -3.12 -m pip install -r app/server/requirements.txt
py -3.12 -m unittest discover -s app/server -v
```

The wolfSSL checkout used for the local build is revision `dd6da70d395a0cb26446326f329678fe3bfb212c` with the existing FPGA hook edits. This firmware does not enable those hooks. The test suite uses real ML-KEM-768, ML-DSA-65, HKDF-SHA256 and ChaCha20-Poly1305. BLE lifecycle and interleaved notification delivery are simulated. Physical BLE, sensor, flash retention and radio behavior require the boards.

## Flash and enroll

1. Connect two nRF5340 DKs over their debug USB ports, with a MAX30102 per DK for live reports. Label the boards A and B. Run the following from the build terminal, replacing each serial placeholder with the corresponding number. Keep the boards' storage partitions intact across normal reflashes.

   ```powershell
   nrfjprog --ids
   west flash -d build --runner nrfjprog --dev-id <SERIAL_A>
   west flash -d build --runner nrfjprog --dev-id <SERIAL_B>
   ```

2. Open each board's application UART at 115200 baud and reset the board. Read its `ENROLL device=… sha256=…` line directly from the trusted USB console. Record the two different IDs and their full 64-character hex fingerprints. A reboot should print the same pair for the same board.
3. With the server stopped, enroll both pairs from the multi-device worktree. Start one server process. Its console is the live per-device dashboard.

   ```powershell
   py -3.12 app/server/server.py --enroll <DEVICE_ID_A> <FULL_SHA256_A>
   py -3.12 app/server/server.py --enroll <DEVICE_ID_B> <FULL_SHA256_B>
   py -3.12 app/server/server.py
   ```

   To use the browser dashboard, start the same server with
   `py -3.12 app/server/server.py --dashboard` and open
   `http://127.0.0.1:8765` on the laptop. It shows enrolled wearables, connected
   links awaiting authentication, and the latest authenticated reading for each
   device. Sending the server's ML-KEM public key is shown separately from
   authenticating a report on the current link. The latest request status is
   separate from the last accepted measurement.

   The server requests one report at a time, taking one turn per eligible
   wearable before repeating. The default minimum interval is 15 seconds per
   wearable and can be changed with `--report-interval SECONDS`. One request
   can wait up to seven seconds. The firmware allows 2.5 seconds for a valid
   sample, then reserves additional time for report preparation and BLE.
   A watch can report an unsuccessful request separately. These status
   responses are diagnostics and do not count as authenticated readings.
   Without a response, the server moves on and gives the board another turn
   when due. The sensor continues sampling
   locally. LED4 indicates local measurement status, and an increasing
   dashboard count confirms delivery. Actual cadence can be longer than the
   requested interval as more devices join.

   Choose a wearable under **Authenticated reading history**. **Latest** reloads
   the newest entries and **Older readings** pages through prior entries. The
   dashboard archives reports accepted while `--dashboard` is running in
   `app/server/reading_history.sqlite3`. The database persists across restarts
   and contains sensor data. Reports from earlier runs without the archive
   cannot be backfilled by replaying packets. The dashboard only listens on
   loopback. Use the regular server command for controlled energy measurements.

   Confirm the banner says `FULL CRYPTO` and all three crypto libraries are available. Use the same server keypair throughout. If a board already trusts a different server, hold its Button 1 during reset to clear its server-key pin, then reconnect in a controlled environment. This operation preserves the board signing identity and sequence counter.

## Physical acceptance checklist

1. Power and connect both boards. Keep valid readings at both sensors through several turns. Confirm that both enrolled IDs show advancing accepted counts and fresh timestamps in the same dashboard run. Remove the finger from A while leaving B active. A's request should time out while B continues reporting. Restore the finger and verify A resumes on a later turn. If connections succeed and reports do not appear, check each sensor's validity, the server key pin, and negotiated ATT MTU. The existing 8-bit fragment count requires ATT MTU at least 24 for a 4,480-byte report.
2. Power off A while B reports. Confirm A goes offline and B's accepted count continues increasing. Power on A and confirm the original UART fingerprint, a fresh connection and a sequence higher than A's last accepted value.
3. Stop and restart the server in the same worktree. Confirm both boards reconnect with the same enrollment and server key files and each resumes above its last accepted sequence.
4. For a deliberate rejection demo, stop the normal server and run `py -3.12 app/server/server.py --replay`, then repeat separately with `--tamper sig`. Expect the duplicate or modified report to be rejected. Return to the normal command before collecting baseline readings.
5. For the persistence check, record A's current ID, fingerprint and last accepted sequence. Cut power to A during reporting, reboot it, and verify that the same identity resumes above its last accepted sequence. Then flash A again using the normal non-erase command and repeat. A skipped sequence is expected if it was saved before a report finished sending. Repeat the power interruption across enough reports to exercise NVS sector rotation. Automated results cover the server storage path, but these checks exercise actual flash retention.

## Security and persistence boundaries

- Enrollment pins the SHA-256 hash of the public signing key using trusted physical access to the board UART. A matching announcement is only a candidate identity until the server verifies a signed and decryptable fresh report. Re-enrolling the same pair is safe, and a different key for an existing ID is rejected.
- The device stores a random ML-DSA seed in its existing on-chip Zephyr NVS flash and reconstructs the signing key at boot. The seed is private material, is cleared from the temporary buffer, and is never sent or logged. This prototype assumes trusted physical/debug access and does not provide tamper-resistant key storage or encrypted NVS.
- Server key pinning remains trust on first use. Pair on a controlled link. Keep the state files and server private key under the server operator's account. Run one server process per state directory. Preserve its files across restarts, and do not roll back the replay database. A factory erase changes device keys. Treat that as explicit operator-managed reprovisioning; do not clear replay state to make old reports pass.
- Each report uses a fresh KEM shared secret and HKDF binds the derived key and nonce to the device ID and sequence. The device saves its incremented sequence before publishing a report. The server flushes the accepted high-water mark before publishing a reading. A missing replay file with an existing server key, or malformed replay state, stops full-security startup. Restore the latest trusted state rather than creating an empty file. Unexpected power loss is still limited by the actual filesystem and storage device. Dashboard counts and latest readings are runtime data.
- An ordinary update must preserve the NVS location, the seed record format, and the key-derivation algorithm. nRF5340 NVS payload CRC is disabled in this build. NVS checks record metadata, but this configuration has no separate payload-corruption check. A changed signing fingerprint must be investigated rather than automatically enrolled.
- The current firmware intentionally keeps a flash commit before each report for the initial energy baseline. If that cost is material, evaluate reserving sequence ranges. Persist the end of a range before using it, then skip unused numbers after reboot. Measure both the ordinary flash write and sector recycling if reporting a flash-energy cost.
