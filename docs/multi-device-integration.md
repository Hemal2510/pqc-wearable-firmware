# MCU-only multi-device bench handoff

## Architecture

Each watch continuously acquires optical samples and offers a report as soon as a valid reading and a provisioned link are available. Its first accepted queue submission establishes its own schedule. Fifteen seconds is the default per-watch interval. A new BLE connection starts a new reporting opportunity. A disconnected watch keeps sampling locally. The gateway sends only the pinned public key during provisioning. It does not schedule reports.

The gateway uses one short-lived assembly per link, a two-report FIFO, and up to two worker slots shared fairly across links. Each link processes its FIFO in arrival order and admits at most one report to the worker pool at once. On overflow the newest arrival is dropped and counted. SQLite and crypto run off the BLE event loop. The pinned Python ML-DSA implementation uses mutable SHAKE state in its fallback wrapper, so verification calls are locked. Decapsulation and SQLite work can overlap across devices. This avoided false rejects during concurrent fixture verification without introducing worker processes. The SQLite transaction advances the per-device replay high-water mark and inserts its reading together. The dashboard can publish the new reading only after commit.

The fixed 4,480-byte signed and encrypted report stays compatible at the byte-layout level. Two formerly reserved encrypted bytes identify synthetic data and the report interval. The gateway uses the hardware-ID-bearing identity announcement from the historical multi-device prototype. A separate watch status message describes the current sensor state. Status before the first authenticated report is advisory. The report itself authenticates the data source and interval. A copied public-key announcement alone cannot claim an authenticated link.

The MCU profile retains 100 Hz continuous optical acquisition, 20 ms polling, burst FIFO acquisition with overflow invalidation, tickless idle, event-driven BLE, encoded watch-key caching, decoded server-key caching, paced retry, and low-power network-core settings. Diagnostic profiles enable the app console. Quiet profiles use GPIO measurement markers with serial and logging disabled. This phase uses the MCU's existing wolfSSL path and decoded key cache. The experimental transposed-matrix cache from the FPGA integration lineage remains outside the fleet baseline.

## Hardware and flash

1. Label the DKs A through E and record the debug-probe serial from `nrfjprog --ids`. For optical tests connect one MAX30102 per DK. Use P1.02 for SDA, P1.03 for SCL and a shared ground. Use the sensor breakout's documented supply and verify compatible pull-ups. Start with the polling control and leave INT disconnected. Synthetic firmware can run with the sensor absent.
2. Extract `build/multi-device-flash.zip` and verify every entry against `SHA256SUMS.txt` before flashing. Start with `multi-diag` on every board.

   ```powershell
   Expand-Archive build/multi-device-flash.zip build/multi-device-flash
   $root = (Resolve-Path build/multi-device-flash).Path
   foreach ($entry in Get-Content "$root/SHA256SUMS.txt") {
       $hash, $file = $entry -split '  ', 2
       if ((Get-FileHash -LiteralPath "$root/$file" -Algorithm SHA256).Hash -ne $hash) {
           throw "Hash mismatch: $file"
       }
   }
   $profile = "$root/multi-diag"
   $snr = '<one probe serial>'
   nrfjprog --program "$profile/cpunet.hex" --family NRF53 --snr $snr --coprocessor CP_NETWORK --sectorerase --verify
   nrfjprog --program "$profile/cpuapp.hex" --family NRF53 --snr $snr --coprocessor CP_APPLICATION --sectorerase --verify
   nrfjprog --reset --family NRF53 --snr $snr
   ```

   Check the exit code of each command before continuing and repeat for all boards. Keep the storage partition and the app/network images from the same package. A chip erase destroys the signing seed, counter and server pin.
3. Open each DK's app UART at 115200 baud and reset. Record `ENROLL device=<decimal> sha256=<64 hex digits>` directly from the trusted debug connection. Check that all five pairs are distinct and that a second reset gives the same pair. A fingerprint change is a commissioning fault to investigate. The debug UART is required for this step, so use a diagnostic profile first.

| Profile | Cadence | Source and console |
|---|---:|---|
| `multi-diag` | 15 s | Optical, UART diagnostics and measurement GPIO |
| `multi-quiet` | 15 s | Optical, measurement GPIO |
| `multi-2s` | 2 s | Optical, UART diagnostics and measurement GPIO |
| `multi-synthetic` | 1 s | Deterministic synthetic sensor, UART diagnostics and measurement GPIO |

Use NCS 2.9.3 and wolfSSL 5.9.1 in the Nordic toolchain shell to rebuild. All variants use the same network fragment. Append `benchmark.conf` to the quiet list to make a matched two-second quiet control. For a one-second optical profile, append a fragment containing `CONFIG_WEARABLE_REPORT_SECONDS=1`.

```powershell
$net = (Resolve-Path app/net-low-power.conf).Path
$wolf = (Resolve-Path wolfssl).Path
$fragments = 'multi-device.conf;measurement.conf;multi-device-diagnostic.conf'
west build --sysbuild -b nrf5340dk/nrf5340/cpuapp app -d build/multi-diag -- "-Dapp_EXTRA_CONF_FILE=$fragments" "-Dhci_ipc_EXTRA_CONF_FILE=$net" "-Dapp_WOLFSSL_DIR=$wolf"
```

## Trusted enrollment and gateway startup

Use a controlled radio environment for first pinning. The watch pins the first server ML-KEM public key it accepts. If a board was pinned to another bench server, hold Button 1 at reset to clear the server pin during controlled provisioning. The board retains its signing identity and sequence. Keep the gateway database in an operator-controlled directory. It contains server private key material, all enrollment bindings, replay counters and sensor history. Keep one gateway instance per installation and retain this database across runs. Use SQLite backup semantics for a live database or stop the gateway before making a complete copy.

```powershell
py -3 -m pip install -r app/server/requirements.txt
New-Item -ItemType Directory -Force gateway-state | Out-Null
$state = 'gateway-state/bench.sqlite3'
py -3 app/server/gateway.py --state $state --init-state
# Repeat with the trusted UART ID and full fingerprint of each board.
py -3 app/server/gateway.py --state $state --enroll <DEVICE_ID> <FULL_SHA256>
py -3 app/server/gateway.py --state $state --max-links 5 --dashboard 2>&1 | Tee-Object gateway-state/bench.log
```

Initialize once for a **fresh isolated deployment**. Finish enrollment with the gateway stopped so it reads the full registry at startup. Open **http://127.0.0.1:8765**. Omit `--dashboard` for a headless run. With `--max-links 5` discovery pauses while all five slots are occupied and resumes when a slot opens. Use `--max-links 1` or `2` for a scan-controlled baseline. The new gateway uses its own SQLite format. Preserve the legacy server key, replay counters, and history if an older deployment exists. In-place import of legacy security state is outside this fresh-bench procedure. Keep the existing legacy server available for those deployments.

## Physical qualification sequence

| Run | Procedure and proposed acceptance criterion |
|---|---|
| One board | Start with A only. Wait for provisioning and put a finger on A. Record the first validity and queued report timestamps from UART. The first report should follow estimator stabilization immediately, without waiting for the 15 s timer. Confirm fresh signed readings and ascending sequence numbers for at least ten intervals. |
| Two-board reproduction | Start A and B with no contact. Apply contact to A, then B midway through an A interval. Both should advance on their own cadence. Remove contact from B for at least two intervals. B should show no valid sensor data and retain its last accepted value. A should continue with no missed opportunity. Reverse roles. Keep both traces and negotiated MTUs. |
| Five independent boards | Power all five, use the same diagnostic profile, and confirm five enrolled identities and five successful authenticated streams. Observe ten consecutive report opportunities per valid device. Require no unexpected sequence gaps, fragment errors, database errors or persistent queue saturation. |
| Five overlapping reports | Apply contact to the five sensors together after links provision. Use a common time base to compare the first report windows. If fingers or sensors are limited, flash all five with `multi-synthetic`, connect them in one discovery batch, and look for overlapping GPIO send windows and five accepted reports in each one-second steady-state interval. If the bursts are staggered, record their measured skew and report the run as sustained load. The offline interleaved fixture test supplies the exact simultaneous case. Synthetic runs qualify transport and gateway processing only. |
| Two-second stress | Flash `multi-2s` and run all five with valid sensor contact for at least 10 minutes when possible. Record per-device offered and accepted reports, queue and commit timing, stale intervals, drops and disconnects. Start with proposed targets of at least 99% per-device delivery and p95 completion from first fragment below the report interval. Record failures by device rather than averaging across the group. |
| Disconnect and restart | Power-cycle C during a report while others remain active. Verify A, B, D and E still progress. C should have the same UART fingerprint and resume above its committed sequence. Restart the gateway with the same database. Repeat a non-erasing reflash of C. Verify its ID, fingerprint, and sequence again. |
| Security | Use the automated signed-fixture tests for replay, modified signature, invalid AEAD tag, duplicate identity, and durable write rejection. On hardware use one authorized test board with an unenrolled fingerprint or a different pinned server and confirm its readings never appear as authenticated. Keep the other streams running. Restore trusted provisioning afterwards. Check that an attempt to change an existing enrollment fails. Never reset replay state to recover a test. |
| Power and performance | Repeat matched single- and five-board quiet runs. Follow the [measurement guide](../measurement/README.md) for the DK and PPK2 supply boundaries. Keep the same optical settings, report interval, central, RF geometry and measurement windows. Record D1 for sensor acquisition, D2 for the crypto pipeline, D3 for BLE submission and D5 for connection state. Compare idle current, accepted report cadence, energy per accepted report and p95 latency. Use a common timing reference for cross-device comparisons. |

## Failure localization

| Symptom | Check |
|---|---|
| Connected, awaiting identity or provisioning | Gateway connection row, negotiated ATT MTU, UART pin match, and the exact fingerprint enrollment. A DPK is a provisioning indication. A verified report proves device authentication. |
| No valid sensor | Watch status and UART, I2C and sensor supply, finger stabilization and FIFO overflow. Compare against the synthetic profile to isolate transport. |
| Watch prepared or sent a sequence that never arrived | D3, UART notification errors, measured MTU and fragment counters. MTU below 24 cannot carry a report with the existing fragment count. A successful watch send means BLE submission. Gateway acceptance is a separate event. |
| Full message arrives but is rejected | Check `queue_full`, `replay`, `signature_error`, `aead_error`, and `storage_error`. The gateway logs separate fragment reception, queue, verification and commit durations on each accepted report. |
| Gateway accepts a report but UI appears stale | Check the gateway log, `/api/status`, and `/api/history?device=<ID>`. The page refreshes every two seconds and shows age since server receipt. The signed device timestamp is boot-relative report construction uptime, so it cannot be subtracted from the PC clock. |

Bench tests are still required for physical BLE capacity, optical validity, actual clock alignment, retention over interruption, and power. Flash hashes verify the built artifacts and offline host tests exercise software behavior.

## Offline validation

The gateway suite uses real ML-KEM, ML-DSA, HKDF and AEAD with simulated BLE links. It passed 12 tests, including five rounds of interleaved five-device reports, independent starts and contact loss, actual callback-driven teardown with a partial report, stable concurrent provisioning IDs, fairness under saturation, invalid framing and MTU, replay and out-of-order sequence handling, atomic rollback on insert failure, and the loopback status and history endpoints. The historical multi-device server suite passed 30 tests, the single-device integration server suite passed five, and the measurement suite passed nine.

A local fixture profile compared one and two worker slots with eight bursts of five reports each. One slot cleared a burst in 283 ms median and 343 ms maximum. Two slots took 279 ms median and 321 ms maximum. Both accepted all 40 reports. These small samples establish host-only functional headroom on this machine. The difference is too small to claim a performance improvement. Two slots let an in-flight commit coexist with another admitted report while the library's lock serializes verification.
