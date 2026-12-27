# Single-device wearable integration and bench handoff

The integration branch starts at FPGA head `0ea205a`. It ports the relevant firmware and measurement changes from `d1d1b07`. The preserved power reference is `ea52d66`. The protocol-3 bitstream is the archived B5 image from `4d5bce4` and `4a4affe`. The report format and FPGA RTL match the baseline.

## Integration phases

- **MCU control (`62b8dbf`).** Continuous optical acquisition at 100 Hz, LED amplitude `0x3F` and 411 us pulse width. Burst FIFO reads invalidate the estimator after overflow. The baseline retains 20 ms sensor polling. Optional IRQ, fast I2C, optical duty cycling and FPU remain independent. Status LEDs, debug timers and the time-sync placeholder are gated. BLE uses event-driven wakeups, paced backpressure and a boot-local cache of the encoded watch key. Sequence persistence fails closed. The decoded and expanded pinned server key is shared by the application cache.
- **B5 reporting (`2b68c9b`).** The wearable selects protocol 3 independently of benchmark startup. Boot probes at 250 kHz and then switches to the archived B5 benchmark rate of 4 MHz. The bridge retains public data across warm jobs and re-provisions on a different pinned-key digest or after successful reset recovery. A failed job uses cached MCU encapsulation and the prepared report is published only after the selected backend succeeds. When the bridge cannot recover or boot cannot validate the image, software continues for the rest of that boot. MCU RNG, packet signing, HKDF, AEAD, counter storage and BLE remain in the application. The compatible packet carries one fresh encapsulation per report.
- **Server (`9030ebb`).** Authenticated reporting requires ML-DSA, ML-KEM and AEAD support. The normal profile uses FIPS 204 signing verification. Report acceptance requires a successful signature, AEAD validation and a committed replay counter. First launch migrates existing JSON replay counters to `app/server/server_state.json.sqlite3`. Preserve this database and the existing server key file across restarts. A malformed legacy state blocks authenticated startup. Server validation time in the JSONL includes the replay transaction. `--reset-state` intentionally clears counters and is for an erased watch in a controlled test.
- **Instrumentation (`8ee2b70`).** Quiet builds use the original GPIO measurement channels and system clock. Diagnostic builds enable UART, the TIMER2 KEM wall clock and application-core scheduler counters. D2 marks the KEM API window in diagnostic builds, and the full crypto pipeline in quiet builds. Scheduler counters show cycles attributed to the crypto thread and all non-idle application threads. The current diagnostics use the 32,768 Hz system cycle source for scheduler accounting. These counters do not separate ISR time or account for the network core. The B5 bridge logs bytes, frames, status transactions, resident hits/loads, attempts, completed jobs, errors, recoveries, and elapsed phase counters. For an authenticated B5 diagnostic report, an attempt with zero jobs indicates fallback. Zero attempts with SPI/link initialization warnings indicates boot fallback.

## Firmware profiles

| Profile | Application fragments in order |
|---|---|
| MCU quiet | `wearable-mcu.conf;low-power.conf;benchmark.conf;measurement.conf` |
| B5 quiet | `wearable-b5.conf;low-power.conf;benchmark.conf;measurement.conf` |
| MCU diagnostic | MCU quiet list followed by `wearable-kem-diagnostics.conf` |
| B5 diagnostic | B5 quiet list followed by `wearable-kem-diagnostics.conf` |

All four use `net-low-power.conf` on HCI IPC. These are matched 2 s report-opportunity builds. Use the pinned wolfSSL v5.9.1 source and NCS 2.9.3 in the Nordic shell. From the integration worktree, set `WOLFSSL_DIR` to the existing pristine source. For each profile set `$name` and `$fragments` from the table, with paths relative to the application directory.

~~~powershell
$net = (Resolve-Path app/net-low-power.conf).Path
west build --sysbuild -b nrf5340dk/nrf5340/cpuapp app -d "build/$name" -- "-Dapp_EXTRA_CONF_FILE=$fragments" "-Dhci_ipc_EXTRA_CONF_FILE=$net"
~~~

Check the app and network configs before flashing. The quiet profiles disable logging and serial. The SDK may keep PRINTK compiled in. The diagnostic pair uses the app console with network serial still off. B5 uses synchronous SPI and polling. Use one override at a time for experiments after the baseline passes, such as `CONFIG_WEARABLE_FPGA_DONE_IRQ=y`, `CONFIG_WEARABLE_FPGA_SPI_ASYNC=y`, or a prequalified `CONFIG_WEARABLE_FPGA_SPI_KHZ` value. The existing combined `fpga-async.conf` is not one of the baseline profiles.

## Offline results

| Check | Result |
|---|---|
| Matched sysbuild profiles | MCU quiet, B5 quiet, MCU diagnostic and B5 diagnostic built for both nRF5340 domains. All four network HEX digests match. Generated configs confirm identical continuous optical settings and 2 s cadence. The B5 ELF calls full encapsulation from the wolfSSL API. The MCU ELF has no full-encapsulation symbol. All eight HEX files passed record checksum and target address-range checks. |
| Configuration regressions | Standalone B5 benchmark built from the integration source. The combined MCU sensor variant built with IRQ, FPU/context sharing, 12 s optical on-time and 400 kHz I2C in the generated app devicetree. This is a build check. Qualify each sensor option independently on the bench. |
| Server | Five tests passed with real ML-DSA, ML-KEM and ChaCha20-Poly1305 fixtures. Covered acceptance, invalid signature, invalid tag, missing verifier, rejected replay after closing/reopening the server database, legacy migration and state read/write failures. |
| Measurement | Nine tests passed for GPIO-gated energy analysis, PPK2 ordering and server event summaries. |
| ML-KEM API | Four host configurations passed 80 ACVP cases each. Both injected offload-failure configurations exercised 25 byte-exact software fallbacks. The full-fallback test builds with the production protocol-3 flags and no matrix benchmark flag. |
| Bridge math | All 16,777,216 CRC state/byte pairs, signed reduction inputs and inverse-scale inputs passed. |
| RTL regression | ACVP-derived full encapsulation and matrix fixtures passed, including warm reuse, replacement and reset. All other checked-in RTL benches passed in the 24 MHz configuration with the exhaustive Barrett model. The initial combined run timed out on the legacy top bench under concurrent build load. The same compiled test passed when run separately, and the remaining benches passed in a second run. |

Repeat the server suite with `py -3 -m unittest discover -s app/server` from the integration worktree, and the measurement suite with `py -3 -m unittest discover -s tests` from `measurement`. The existing host and RTL test runners are in `fpga/scripts`. Use the local saved ACVP corpus and the same pristine wolfSSL input. These tests do not measure wearable performance or exercise real BLE, SPI, optical behavior, rail energy or concurrent operation.

## Flash package

`wearable-fpga-flash.zip` contains the quiet and diagnostic pairs, with the exact app and network HEX, effective configs and devicetrees. The two B5 directories include the same archived protocol-3 DFU and raw bitstream. Each profile uses the same network binary. Unpack the archive, verify every entry, then select one profile directory.

~~~powershell
Expand-Archive wearable-fpga-flash.zip wearable-fpga-flash
$root = (Resolve-Path wearable-fpga-flash).Path
foreach ($line in Get-Content "$root/SHA256SUMS.txt") {
    $hash, $file = $line -split '  ', 2
    if ((Get-FileHash -LiteralPath "$root/$file").Hash -ne $hash) {
        throw "Hash mismatch for $file"
    }
}
$profile = "$root/mcu-diag"
~~~

## Wiring

Use the nRF5340 DK and OrangeCrab LFE5U-25F-6. Use the MAX30102 wiring and rail setup from the previous power bench. Verify breakout voltage and I2C pull-ups. Connect MAX30102 SDA to P1.02 and SCL to P1.03, with a shared ground. The app uses Arduino I2C at 100 kHz and sensor address `0x57`. Optional MAX30102 INT is P0.28 and stays disconnected for the polling control.

| Signal | nRF5340 | OrangeCrab ECP5 site |
|---|---|---|
| CS, active low | P1.12 | A8, CS11 route |
| SCK, SPI mode 0 | P1.15 | N17 |
| MOSI | P1.13 | B10 |
| MISO | P1.14 | B9 |
| BUSY | Logic analyzer only | B8 |
| DONE, optional later variant | P0.29 | C8 |
| Ground | GND | GND |

Confirm the OrangeCrab site-to-pad mapping and compatible I/O levels before connecting. Use the CS11 FPGA image with A8. The historical M18 route uses a different image. Do not connect additional power feeds to a metered rail. See the [measurement guide](../measurement/README.md) for DK/PPK2 boundaries and GPIO wiring.

## Physical sequence

1. Reproduce B0, B1-size, B1-speed and B5 from the archived package, using the [resident benchmark handoff](fpga-resident-benchmark.md). Capture both key trials, all raw output and the logic analyzer clock. Include failures and keep cold, replacement and warm runs separate. The suite can replay the intervening B2-B4 profiles for attribution.
2. Verify the integrated package hashes. Select the intended DK programmer with `nrfjprog --ids`. Program the package's `cpunet.hex` on CP_NETWORK and `cpuapp.hex` on CP_APPLICATION. Keep existing NVS unless this is a deliberate enrollment test. Fresh provisioning uses a separate test setup.

   ~~~powershell
   nrfjprog --program "$profile/cpunet.hex" --family NRF53 --snr $snr --coprocessor CP_NETWORK --sectorerase --verify
   nrfjprog --program "$profile/cpuapp.hex" --family NRF53 --snr $snr --coprocessor CP_APPLICATION --sectorerase --verify
   nrfjprog --reset --family NRF53 --snr $snr
   ~~~
3. Start with MCU diagnostic and the FPGA disconnected. Start `py -3 app/server/server.py --measurement-events <run.jsonl>`. Verify enrollment, signature and AEAD acceptance, accepted sequence progression, sensor stabilization and reconnect. Reboot the watch and restart the server independently. Preserve the server replay database for its restart case. Check controlled tamper rejection in separate runs and verify no sequence state advances from a rejected report.
4. For B5, enter OrangeCrab DFU, check the device with `dfu-util -l`, then program `dfu-util -d 1209:5af0 -a 0 -D orangecrab.dfu` from the package. Boot the OrangeCrab in user mode, flash B5 diagnostic and capture the 115200 UART from reset. The first report should log one load and one completed job. A steady warm report should log one hit and one job, with zero unexpected bridge errors. Repeat with FPGA reset during a controlled job, an absent or incompatible FPGA at boot, and an authorized re-pair to a new server key. Verify recovery or authenticated cached MCU fallback and that a successful re-provision loads the new key.
5. Measure CS, SCLK, BUSY, D1 (sensor read), D2 (KEM), D3 (BLE submission) and D5 (connection) on a common analyzer time base. SCLK bursts give wire time, inactive CS intervals give inter-transaction gaps and BUSY gives actual compute time. D2 brackets wearable KEM wall latency, including randomness and any first-use key preparation. The archived benchmark reports randomness separately. Compare scheduler counters and cleanup timestamps within the same operation. Do not sum overlapping SPI, wait and cleanup counters. Keep live SPI payloads out of logs and analyzer exports because this link carries KEM secret material. Correlate the sensor marker during sustained FPGA work and record missing or invalid sensor windows, optical quality and queue behavior.
6. Flash the quiet pair for energy runs and disconnect the programming/console path as appropriate for each documented DK supply mode. Use the same sensor settings, RF geometry, central, 2 s cadence and observation windows. Measure the DK/MCU plus sensor, OrangeCrab input including idle, and the combined system boundary with regulator losses accounted for. Mark boot, advertising, reconnect, no-finger idle, steady reporting, and recovery as separate windows. Record accepted report count, latency distribution and energy per accepted report. Use shorter-lived bench data and a common timing reference for cross-device latency.

Stop qualification on an unexpected fallback, authentication or replay failure, optical regression or unexplained packet loss. Bench numbers are pending. Offline passing runs do not establish a latency or energy improvement.
