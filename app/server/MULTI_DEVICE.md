# Two-wearable prototype

The application and network-core images are built together. Both boards use the same image. The 32-bit device ID on the wire is derived from Nordic hardware identity. A collision requires explicit resolution, since enrollment refuses to bind a second signing key to an occupied ID. The encrypted report format is unchanged. The signing-key announcement now includes the device ID, so use this branch's firmware and server together.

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

   Confirm the banner says `FULL CRYPTO` and all three crypto libraries are available. Use the same server keypair throughout. If a board already trusts a different server, hold its Button 1 during reset to clear its server-key pin, then reconnect in a controlled environment. This operation preserves the board signing identity and sequence counter.

## Physical acceptance checklist

1. Power and connect both boards. With valid readings at both sensors, confirm that two enrolled device IDs independently become online and show heart rate, SpO2, last receive time and advancing accepted counts. If connections succeed and reports do not appear, check each sensor's validity, the server key pin, and negotiated ATT MTU. The existing 8-bit fragment count requires ATT MTU at least 24 for a 4,480-byte report.
2. Power off A while B reports. Confirm A goes offline and B's accepted count continues increasing. Power on A and confirm the original UART fingerprint, a fresh connection and a sequence higher than A's last accepted value.
3. Stop and restart the server in the same worktree. Confirm both boards reconnect with the same enrollment and server key files and each resumes above its last accepted sequence.
4. For a deliberate rejection demo, stop the normal server and run `py -3.12 app/server/server.py --replay`, then repeat separately with `--tamper sig`. Expect the duplicate or modified report to be rejected. Return to the normal command before collecting baseline readings.

## Security and persistence boundaries

- Enrollment pins the SHA-256 hash of the public signing key using trusted physical access to the board UART. A matching announcement is only a candidate identity until the server verifies a signed and decryptable fresh report. Re-enrolling the same pair is safe, and a different key for an existing ID is rejected.
- The device stores a random ML-DSA seed in its existing on-chip Zephyr NVS flash and reconstructs the signing key at boot. The seed is private material, is cleared from the temporary buffer, and is never sent or logged. This prototype assumes trusted physical/debug access and does not provide tamper-resistant key storage or encrypted NVS.
- Server key pinning remains trust on first use. Pair on a controlled link. Keep the state files and server private key under the server operator's account. Run one server process per state directory. Preserve its files across restarts, and do not roll back the replay database. A factory erase changes device keys. Treat that as explicit operator-managed reprovisioning; do not clear replay state to make old reports pass.
- Each report uses a fresh KEM shared secret and HKDF binds the derived key and nonce to the device ID and sequence. The device saves its incremented sequence before publishing a report. The server persists the accepted high-water mark before publishing a reading. Dashboard counts and latest readings are runtime data; enrollment and the replay high-water marks persist.
