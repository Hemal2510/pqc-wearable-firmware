# MCU wearable energy experiments

The reproducibility anchor is the local tag `power-optimization-pre-implementation` at
`d1d1b07`. The original measurement firmware is `ea52d66`. The profiles below
export historical sources without switching or merging another branch. Run in
the nRF Connect SDK 2.9.3 terminal from the repository root. The manifest records
the documented baseline wolfSSL revision `dd6da70d395a0cb26446326f329678fe3bfb212c`.
The workstation's wolfSSL source has no usable Git metadata. The archived source
tree digest is the identity of the files actually used for the offline builds.
A clean checkout of the manifest pin should be verified before identifying it as
the source of a physical run.

## Build matrix

| Profile | Workload and controlled comparison |
|---|---|
| `original` | Frozen `ea52d66` measurement firmware. Fixed 2 s profile. |
| `previous` | Prior power-optimized firmware at the reference tag, with 2 s or 20 s reports. The periodic optical experiment is available by appending its original fragment. |
| `control` | Continuous red/IR, new firmware, default optimized settings and matrix caches off. Compare 2 s and 20 s with optical settings fixed. |
| `primitive` | Standalone app-core wolfCrypt benchmark with Bluetooth and I2C disabled. D2 marks the selected primitive. No network image is built. |
| `kem-library` | Primitive plus the wolfCrypt ML-KEM library cache flag alone. Imported sender public keys do not populate this cache in the inspected library. |
| `resident-kem` | Primitive plus the cache flag and import-time expansion into the same library-owned public matrix. |
| `resident-dsa` | Primitive plus the ML-DSA public matrix cache with the signer retained. Private-vector caching is disabled. |
| `resident-both` | Both resident variants. |
| `thumb2` | Primitive with wolfCrypt's Cortex-M Thumb-2 ML-KEM backend. Inspect ML-KEM symbols in the linked ELF. Keep SHAKE, SHA-256 and other primitive backends fixed for comparison. |
| `cpu128` | Primitive with application HCLK divider set for 128 MHz. Confirm the actual frequency before using the capture. Use the default primitive as the 64 MHz candidate. |
| `speed`, `lto-control`, `lto` | Compiler speed, local ISR tables alone, and local ISR tables plus LTO. Compare LTO against the matching ISR-table control. Archive compiler flags, maps and known-answer results per build. |
| `idle` | Application startup with sensing and BLE initialization skipped. Network-core image is still part of this system build. |
| `sensor` | Continuous baseline optical acquisition and processing without BLE initialization. |
| `ble` | Advertising and GATT connected idle without sensor or PQC initialization. |
| `contact` | Sensor-only low-current search and continuous active red/IR with the FIFO IRQ option. |
| `integrated` | Contact sensing, both resident caches, callback-assisted BLE backpressure, and optional negotiated 2M PHY. Keep per-report encapsulation and signing. |

```powershell
.\measurement\build_profile.ps1 -Profile original
.\measurement\build_profile.ps1 -Profile previous -ReportSeconds 2
.\measurement\build_profile.ps1 -Profile control -ReportSeconds 2
.\measurement\build_profile.ps1 -Profile control -ReportSeconds 20
.\measurement\build_profile.ps1 -Profile primitive -Operation 3 -Iterations 200 -Warmup 0
.\measurement\build_profile.ps1 -Profile resident-kem -Operation 3 -Iterations 200 -Warmup 0
.\measurement\build_profile.ps1 -Profile resident-kem -Operation 16
.\measurement\build_profile.ps1 -Profile resident-dsa -Operation 7 -Iterations 500 -Warmup 10
.\measurement\build_profile.ps1 -Profile contact -ExtraFragment sensor-contact-measurement.conf
.\measurement\build_profile.ps1 -Profile integrated -ReportSeconds 2
west flash -d build/research-matrix/integrated-2s
```

The script prints the directory to flash. For a primitive run, check that the
selected board is the intended test DK. A standalone build cannot prove that a
previously programmed controller is inactive. Verify the network-core hold/reset
state and exclude or power down the sensor breakout on the isolated rail.
Capture the original board and board-isolated supply boundaries separately.

Primitive IDs are 0 empty gate, 1 ML-KEM key generation, 2 public-key import,
3 encapsulation, 4 decapsulation, 5 ML-DSA initialization, 6 ML-DSA key
generation, 7 signing, 8 verification, 9 HKDF, 10 AEAD encryption, 11 AEAD
decryption, 12 RNG initialization, 13 steady RNG output, 14 hardware-backed
entropy acquisition, 15 DRBG reseed with fresh seed bytes supplied before the
gate, and 16 resident ML-KEM public-matrix expansion. ID 16 requires the
resident-import profile. ID 17 measures the isolated report crypto pipeline on
synthetic input, with fresh encapsulation, production HKDF, AEAD, signed
transcript and in-memory sequence. It excludes NVS, sensor and radio. The
integrated pipeline gate includes NVS sequence persistence. Setup and prerequisite inputs are outside D2. The
benchmark checks an RFC 5869 HKDF vector at startup and checks KEM, signature
and AEAD round trips outside the gate for relevant iterations. D3 pulses once
after a successful primitive run. A missing pulse or unexpected count invalidates
the run. Use `-Diagnostic` in a separate run for UART summaries and main stack
high-water measurements. Keep UART and the debugger disconnected or inactive
during comparable current captures.

Cold setup is D0. The first un-warmed D2 operation is the first execution with
that run's initialized inputs. It does not include key import or the initial
matrix population. Measure these separately with IDs 2 and 16, and capture
first-contact integrated D2 mode 0 for pipeline setup effects. Use ID 0 and
a matched idle interval to quantify marker and background costs. Compare
resident and reference cold totals separately from warm medians. If the cold
total includes the first operation, the break-even count is
`1 + ceil(max(0, cold_resident - cold_reference) / (warm_reference - warm_resident))`
when warm savings are positive. Report uncertainty and skipped or failed jobs.

## GPIO and PPK2 procedure

| PPK2 | DK pin | Integrated and sensor workloads | Isolated primitive workload |
|---|---|---|---|
| D0 | P0.04 | Boot after GPIO setup | Benchmark initialization, including HKDF self-test and fixtures |
| D1 | P0.05 | Sensor acquisition and processing | Unused |
| D2 | P0.06 | Crypto group or selected operation | Selected primitive |
| D3 | P0.07 | BLE submission window | Success pulse at end of run |
| D4 | P1.04 | Advertising phase | Unused |
| D5 | P1.05 | Connected phase | Unused |
| D6 | P1.06 | Optional FIFO burst transaction | Unused |
| D7 | P1.07 | Optional HR/SpO2 estimator gate, or confirmed-contact level with the contact measurement fragment | Unused |

D2 modes 0?5 remain pipeline, KEM call including cold setup, HKDF, AEAD
encryption, signing and NVS sequence persistence. Modes 6?13 are KEM key
generation, public-key decode, DSA initialization, DSA key generation, RNG
initialization, signing message preparation, entropy acquisition and resident
ML-KEM matrix expansion. Some events occur only at boot or after successful
enrollment. Mode 0 captures application crypto and sequence persistence. BLE
submission, controller RF and server acceptance are separate events.

1. Record board and breakout revisions, supply boundary, measured voltage,
   clock, debugger state, workload, firmware and dependency identities.
   Calibrate with a known load. Confirm common ground and logic-reference
   voltage before connecting digital inputs, and review the actual GPIO and
   pinmux against the board revision. The optional MAX30102 open-drain INT is
   wired to P0.28 with a compatible pull-up.
2. Use the PPK2 Source Meter only when it supplies the selected rail. For an
   externally powered setup use Ampere Meter and capture/export with the Nordic
   GUI. Archive raw samples, including digital states and pre/post-roll. Record
   optical LED rail, core/breakout rail and full-system input independently
   when they are separately accessible. Reconcile regulator losses.
3. For isolated operations, alternate reference and candidate runs across
   resets. Use the same sample rate, clock, voltage, idle time, operation,
   setup and marker settings. Include the empty gate and marker-off or quiet
   control where applicable. Measure consecutive warm operations separately
   from first-use measurements.
4. For sensor tests, timestamp physical contact with a fixture trigger on an
   otherwise unused PPK2 input. Capture contact, loss, long uninterrupted red/
   IR acquisition and motion/ambient-light trials. Compare default red/IR
   search with `sensor-search-ir.conf` as a separate variable. The latter
   switches off red illumination during search while retaining the two-slot
   FIFO format. Validate dark-channel behavior and return to active red/IR.
   Record FIFO overflow, invalid windows, time to first valid output and
   comparison to the original sensor stream.
5. For integrated trials run the normal server with
   `--measurement-events path-to-run.jsonl`. Use the same central, report
   cadence, RSSI geometry and window duration. Exercise reconnect and re-pair
   on a test identity. D3 is firmware queue submission. Use a separate
   controller trace or air sniffer for RF activity, and the server JSONL for
   acceptance. Correlate by run/connection/sequence and align clock domains
   using a shared trigger before reporting one-way latency.
6. Record continuous-contact and no-contact mean power independently, as well
   as cold boot, advertising and reconnect energy. Acceptance for the power
   target is below 5 mW at the intended full wearable supply boundary with
   continuous acquisition, comparable optical quality and authenticated
   delivery at the stated cadence. Proposed bench latency targets are p95
   contact confirmation under 150 ms and first valid result within 8 s on a
   stable fixture. These are experiment criteria for review. Require no
   unexplained FIFO gaps, no acceptance of invalid signatures or duplicates,
   and successful recovery from a forced disconnect/re-pair.

```powershell
py -3.12 measurement/archive_build.py build/research-matrix/integrated-2s build/evidence/run-01 --ncs C:/ncs/v2.9.3/nrf
py -3.12 measurement/analyze_gates.py raw.csv run-manifest.json build/results/run-01 --plot
Push-Location measurement
py -3.12 -m unittest discover -s tests
Pop-Location
```

The manifest for analysis is JSON with `firmware_commit`, `dependency_revisions`,
`build_configuration`, `clock_hz`, `voltage`, `boundary`, `workload`,
`sample_rate_hz` and `gates`. For example, set `"gates": {"crypto": 2,
"ble_submission": 3}`. The raw CSV defaults are `time_s,current_ua,digital`,
where digital is a packed byte. Override names and scale factors via
`columns.time`, `columns.current`, `columns.digital`, `columns.time_scale`
and `columns.current_scale`. The live `measurement/measure.py` recorder remains
available for Source Meter acquisition. Preserve its run files alongside this
analysis.

Supply `matched_idle_ma` only from a matched hardware/window experiment. Gross
gate energy includes concurrent loads, and overlapping windows must not be
summed. Adjacent logic edges and missed samples limit the accuracy of short
windows. Optional `delivery` contains `attempted` and `authenticated` counts
from the same selected trace interval. Supply `operation_failures` by gate
name when a synchronized diagnostic record establishes those counts. An
incomplete GPIO window alone does not establish an operation failure. The
report computes whole-window energy
per authenticated report and the delivery failure fraction. A clipped or
gapped trace cannot establish isolated operation energy. Keep the full raw
trace, the window-selection method and rejected-run reasons.

## Security, evidence and open measurements

The isolated RNG uses the SDK's cryptographic entropy API. The old wolfCrypt
Zephyr port called `sys_rand_get`, which can fill from a cycle timer when the
entropy driver fails. The new binding propagates failure and preserves the
wolfCrypt Hash_DRBG. The integrated server now requires a verified signature
for authenticated acceptance. The watch packet layout, ML-KEM-768, ML-DSA-65,
per-report fresh randomness, AEAD and persistent sequence allocation remain
the same. The resident import adapter uses the library's existing matrix
generation routine and cache slot, and rejects incompatible library layouts at
build time. It retains only the public matrix. The pinned-key mutex serializes
import and encapsulation, and successful unpair invalidates the resident key
immediately. Run the forced reset, key rotation, reconnect-with-queued-report
and flash failure cases on a bench identity before using these images in a
long-running trial.

Offline checks cover native Python gate accounting and the server's standard
FIPS 204 acceptance, signature rejection and replay state across restart using
independently generated fixture keys. The on-target primitive checks and
cache-lifecycle tests still require execution on the DK. A linked firmware
image does not prove hardware runtime behavior. The ARM object map verifies
Thumb-2 ML-KEM symbols. Compare normalized flash/RAM totals and symbol sizes
for each matched build, and obtain stack high-water from a separate diagnostic
run before reducing stack allocation.

The current gates do not isolate every internal event. Separate ML-DSA matrix
expansion, flash maintenance/read/write, app idle residency, peripheral clocks
and controller RF need SDK or library trace points or independent captures.
An automatic reseed inside a primitive is part of that primitive's window
unless separately instrumented. No private-vector variant, new arithmetic
implementation, session security protocol, or NVS write amortization is part
of this comparison. The next validation order is isolated primitive correctness
and energy, then physical cache lifecycle, then sensor and controller power,
and finally integrated 2 s and 20 s trials.

Compare published work at matched security level and operation boundary. Record
whether published results include key import, matrix expansion, RNG, radio,
MCU, sensor or whole-board regulation. Extract clock, voltage, compiler,
memory constraints, number of iterations and statistic type before comparing
cycles or energy. Use energy per operation and latency distributions for
primitives, and energy per authenticated report and mean rail power for the
complete wearable. Keep absolute measurements alongside incremental estimates.

Hardware references: [MAX30102 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX30102.pdf),
[Nordic DK current measurement](https://docs.nordicsemi.com/r/bundle/ug_nrf5340_dk/page/ug/dk/hw_measure_current.html),
[PPK2 connectors](https://docs.nordicsemi.com/r/bundle/ug_ppk2/page/ug/ppk/ppk_user_guide_connectors.html).

### Offline build results

These are linker totals in bytes. They include reserved stack and heap, and
do not measure runtime high-water or power.

| Build | Flash | RAM |
|---|---:|---:|
| Standalone reference, encapsulation | 89,072 | 136,416 |
| Standalone Thumb-2, encapsulation | 89,216 | 136,416 |
| Standalone combined matrix residency, encapsulation | 89,424 | 152,816 |
| Standalone combined residency, isolated report pipeline | 99,984 | 157,312 |
| Standalone 128 MHz diagnostic | 90,144 | 136,464 |
| Standalone LTO with local ISR table declarations | 83,232 | 136,392 |
| Contact sensor-only with IR illumination and contact marker | 88,344 | 114,684 |
| Integrated application core | 155,576 | 199,268 |
| Integrated network core | 152,384 | 43,416 |

The matched standalone encapsulation link maps show **16,400 bytes** additional
reserved RAM for both matrix options together. The additional RAM includes
benchmark fixture key objects. Measure one cache at a time for the actual
per-application trade-off. The isolated benchmark config reserves a 32 KiB main
stack. Compare diagnostic high-water across cold and warm operations, including
large signing tails, before right-sizing it. The 128 MHz entry includes extra
UART and stack diagnostics and is unsuitable as a memory delta for the divider
alone. The LTO entry needs its local-ISR-table control for attribution. None of
these builds was flashed during offline validation.

The local wolfSSL source digest for this build series is
`0dcca57772ca992a3bb72e5cb89df7fcc43e21243f588e04be036a69fa799ce2`.
The NCS nrf repository revision is
`6961c01f95c2ec9f0f61870b68904bd398811f49`. The Python suite completed
12 tests, including overlapping and incomplete marker windows and host replay
checks. A synthetic CLI capture generated CSV, JSON, Markdown and a PNG plot.
