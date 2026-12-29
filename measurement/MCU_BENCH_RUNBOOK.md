# Evening bench runbook — isolated nRF5340 cryptographic energy

Use only the standalone application-core images on `power-optimization`. Real
wolfCrypt operations consume fresh target randomness and use synthetic inputs.
No MAX30102, FPGA, BLE peer, server, or integrated image is needed.

**Start with E00.** The [exact per-ID command sheet](../research/mcu/experiment-commands.md)
contains all 27 build, program, capture and analysis commands in order. Regenerate
it from a Nordic SDK 2.9.3 PowerShell terminal at the repo root if needed.

```powershell
py -3.12 -m pip install -r measurement/requirements.txt
py -3.12 measurement/measure.py check --ppk2
New-Item -ItemType Directory -Force build/mcu-bench-session | Out-Null
py -3.12 measurement/mcu_bench_session.py plan |
    Set-Content -Encoding utf8 build/mcu-bench-session/experiment-commands.md
$Port = 'COM7' # Replace with the port identified as this PPK2.
$Hardware = 'PCA10095 rev <PCB marking>; PPK2 <serial>; P22 VDD_nRF; SW6 nRF ONLY'
```

Use the same hardware string and measured boundary for matched runs. Use a
clean source checkout for builds. To recreate the measured firmware, use
`git worktree add --detach build/mcu-measured-source 2d280e9e51c3efe08383a8eaaa54e91ecaaa4fb0`
and follow the same commands from that checkout with its own build and capture
directories. Supply the matching wolfSSL tree and verify it against the
[published fingerprint and build manifests](../research/mcu/README.md).
The capture driver requires a build with no tracked source differences.

The measured wolfSSL tree is reproducible from the public revision below.
Run these commands from the firmware checkout. Keep an existing matching
dependency in place if it already matches the per-file hashes.

```powershell
git init wolfssl
git -C wolfssl -c core.autocrlf=false fetch --depth 1 https://github.com/wolfSSL/wolfssl.git dd6da70d395a0cb26446326f329678fe3bfb212c
git -C wolfssl -c core.autocrlf=false checkout --detach FETCH_HEAD
```

## 1. Wire and qualify the measurement setup

1. With all supplies disconnected, identify the DK's PCA10095 revision and
   compare the silkscreen with its schematic. Remove sensor and FPGA cables,
   shields, coin cell and Li-Po. Disconnect P21 supply, J3 USB and external
   debugger cables. Confirm that external flash still uses its default
   switched supply. Use **SW9 VDD**, **SW10 VEXT→nRF OFF**, and **SW6 nRF
   ONLY** for capture. Leave SW8 in its normal ON position while capturing.
2. For the **P22 VDD measurement break**, open SB40 if it has never been
   opened, following the Nordic board instructions with the DK unpowered.
   Leave SB41 and P23 alone. Remove any P22 bypass jumper during measurement.
   With power off, confirm the break and identify the **VDD_nRF load-side
   contact** of P22 using the board schematic and continuity to the SoC-side
   VDD_nRF net. P20 pin 1 is labelled VDD_nRF on the documented connector
   revision. Do not infer the load-side contact from header orientation or
   from an nRF9160/nRF7002 photo. If the contact cannot be positively
   identified, stop before applying voltage.
3. Connect the following, using the **PPK2 USB DATA/POWER** port to the PC.
   Leave PPK2 VIN open in Source Meter mode. Use short leads. Connect ground
   first and leave the PPK2 output off until ready.

   | From | To |
   |---|---|
   | PPK2 power VOUT | P22 **load-side VDD_nRF**, with SB40 open and P22 unbridged |
   | PPK2 power GND | DK ground, for example a GND pin on P1 |
   | PPK2 logic VCC | Same DK-side VDD_nRF rail as VOUT |
   | PPK2 logic GND | Same DK ground |
   | PPK2 D0 | DK Arduino A0 / P0.04, initialization |
   | PPK2 D2 | DK Arduino A2 / P0.06, operation |
   | PPK2 D3 | DK Arduino A3 / P0.07, completion |
   
   Leave D1 and D4–D7 unwired. Use **3.000 V nominal**, **100 kSa/s native**,
   automatic current range and no downsampling on raw captures. Verify
   polarity and voltage at the DUT with a DMM. Use actual measured voltage in
   analysis and keep it within 10 mV between comparison runs. Do not connect
   PPK2 power to a signal pin or use GPIO logic VCC as the DUT supply lead.
   [DK setup and SB40](https://docs.nordicsemi.com/r/bundle/ug_nrf5340_dk/page/ug/dk/prepare_board.html) ·
   [Board power-source switches](https://docs.nordicsemi.com/r/bundle/ug_nrf5340_dk/page/ug/dk/power_source.html) ·
   [SW6 nRF ONLY](https://docs.nordicsemi.com/r/bundle/ug_nrf5340_dk/page/ug/dk/nrf_only_mode.html) ·
   [PPK2 logic-port wiring](https://docs.nordicsemi.com/r/bundle/ug_ppk2/page/ug/ppk/logic_port.html) ·
   [PPK2 source mode](https://docs.nordicsemi.com/r/bundle/ug_ppk2/page/ug/ppk/measure_current_source_meter.html)
4. Before the first DK run, check open/no-load current and verify a known
   load, for example a measured 1 kΩ resistor at 3 V, approximately 3 mA.
   Keep the resistor test separate from the DK and save its trace or meter
   reading. Investigate unexpected offset, clipping or unstable voltage
   before continuing. If using the Nordic Power Profiler GUI for setup,
   turn its DUT output off and close it before opening the Python recorder.
   Only one process should own the PPK2.
5. For **every new image**, stop acquisition, turn the PPK2 output off and
   physically remove its VOUT lead from P22. Unplug DK power before changing
   shunts. If SB40 is open, temporarily bridge P22 with its jumper for
   programming. Select SW6 DEFAULT, connect the DK programmer USB at **J2**,
   and run the row's `west flash -d ...`. Select the intended DK if prompted.
   Disconnect J2, remove the P22 shunt, set SW6 nRF ONLY, reconnect VOUT to
   the verified load side, and leave the DK unpowered. Never bridge P22
   with the PPK2 and programmer supplies connected.
6. Confirm the selected build has no HCI IPC image and that
   `CONFIG_SOC_NRF53_CPUNET_ENABLE`, `CONFIG_BOARD_ENABLE_CPUNET`, BT,
   serial and I2C are disabled in its generated `zephyr/.config`. A true
   power cycle holds the network core in reset by default. This app does not
   release it. A previously programmed network image can remain in flash.
   There is no need to erase it or alter a baseline. If confirming the
   Force-OFF register via SWD, do that in a separate diagnostic run, then
   unplug SWD and power-cycle before measuring. A USB reset with the debugger
   still attached is unsuitable for idle measurements.
   [Nordic reset behavior](https://docs.nordicsemi.com/r/bundle/ps_nrf5340/page/chapters/reset/doc/reset.html) ·
   [Nordic network Force-OFF](https://docs.nordicsemi.com/r/bundle/ps_nrf5340/page/chapters/pmu/doc/pmu.html-unique_1091694749)

## 2. Run every row the same way

1. Build and program exactly the image listed for the ID. The operation is
   selected at compile time. No boot-time menu is available. Each new row
   needs one program cycle. For extra replicates of that row, **leave that
   image in place** and run capture again with `r02` or `r03`. The
   recorder power-cycles the DUT, so no manual reset is needed.
2. While the DK is unpowered and the PPK2 is wired in Source Meter mode,
   issue the row's `capture` command. It records a **2 s unpowered
   pre-roll**, enables 3 V, records for the row's duration, and switches
   off the DUT when finished. Do not press reset or stop the trace early.
   The window includes boot, setup, the final pulse, and at least 3 s of
   powered idle if the operation completed in time. If a run ending at the
   capture limit lacks the tail, repeat at a new replicate name with
   `--duration <larger-seconds>`. Keep the failed attempt. A timeout
   alone does not identify the failure cause.
3. Expect **one D0 pulse** for benchmark setup after marker GPIO
   configuration. D0 excludes reset and Zephyr boot before main, but the
   trace includes that interval. Expect exactly the row's **D2 count**,
   one pulse per measured operation. The build has **zero unmarked
   warm-up iterations** and **100 ms sleep before each attempt**. D2
   excludes separately prepared inputs and post-operation validation.
   There is **one approximately 20 ms D3 pulse** after all attempts
   and cleanup succeed. D3 in this build means successful completion.
   Its absence invalidates the run, even if the D2 count looks right.
4. Run the row's analysis command with the measured voltage. Native files
   are `build/mcu-bench-session/<ID>/<replicate>/<UTC>/raw.ppk2` and
   `raw.csv`. The helper also saves instrument calibration and capture
   metadata, archived build/config/map/macros, `manifest.json`,
   `acceptance.json` and `analysis/{windows.csv,report.json,report.md,energy.png}`.
   Do not reuse a run name. An invalid raw capture stays in its original
   directory.
5. Check one D0, exact D2 count, an uncut D3 in the right order, a complete
   capture sample count and valid settled idle. The helper integrates the
   2 s from D3 falling edge +1 s to +3 s. Confirm that interval visually
   for E00 and after any wiring, clock or current-floor change. E00 reports
   the two-GPIO-edge empty-gate control and has the same benchmark setup.
   The all-off pre-roll is instrument baseline, while the powered tail is
   System ON idle. Never substitute one for the other. D2 pulses with
   fewer than five native samples are flagged as unresolved for summary
   energy. Keep their raw windows and report the resolution limit.
   The current recorder generates timestamps from nominal sample indices.
   Sample count and markers detect many failures but cannot establish
   that every USB sample arrived at a uniform interval.

### Strict order

| IDs | Execution order | Measured iterations |
|---|---|---|
| E00 | Empty gate and idle calibration | 30 |
| E01–E04 | ML-KEM-768 keygen, public-key import, encapsulation, decapsulation | 60 each |
| E05–E08 | ML-DSA-65 initialization, keygen, signing, verification | 60, 60, 150, 60 |
| E09–E11 | HKDF-SHA256, ChaCha20-Poly1305 encrypt, decrypt | 60 each |
| E12–E15 | RNG init, steady RNG, hardware-backed entropy, explicit DRBG reseed | 60 each |
| E16–E17 | Resident ML-KEM matrix expansion, complete isolated report crypto | 60, 75 |
| R01–R04 | Library-cache-only encapsulation, resident encapsulation, resident signing, combined resident report pipeline | 60, 60, 150, 75 |
| O01–O05 | Thumb-2, 128 MHz, compiler speed, local ISR-table control, LTO with local ISR tables | 60 each |

To prebuild offline, execute just the `build_profile.ps1` line for each
configuration in the command sheet, in order. Each row writes to its own
profile/operation directory. Keep each image with its `profile.json` and
verify the generated Kconfig before connecting hardware. After moving to
programming wiring, use `west flash -d <row-build-dir> --skip-rebuild` only
for a verified prebuilt image. The archived [prebuild records](../research/mcu/prebuild.json)
cover E01 through O05. E00's build evidence is in the session archive.

Use the [command sheet](../research/mcu/experiment-commands.md) for
exact build paths and capture durations, which are **12–90 s after power-on**
depending on workload. The essential pass is E00–E17 then R01–R04. After
E00 passes, keep **r02/r03** on the current image for E03, E07, E17 and
R01–R04 where time permits. Record paired runs under the same replicate
name for each reference/candidate comparison. For publication, add a
follow-up alternating reference/candidate reflash sequence to bound drift.
Keep the first-pass and alternation data independently labelled.

O01–O03 compare against E03. O04 quantifies the local ISR-table change
independently. Compare O05 with **O04**, because this Zephyr LTO variant
requires the local ISR-table setting. Verify the generated Kconfig and link
map before interpreting a result. Verify actual 64 and 128 MHz on a
separate diagnostic pass using the reported SystemCoreClock and, if available,
a frequency/cycle check. The energy helper records expected clocks. Discard a
clock comparison if the diagnostic evidence disagrees. No combined
Thumb-2/128 MHz/LTO preset is validated for this session. R04 is the supported
combined **residency** experiment.

## 3. Correctness and interpretation

- D0 includes the RFC 5869 startup KAT and key fixture setup. For
  encapsulation/decapsulation, signing/verification, AEAD and isolated
  pipeline, firmware validates relevant round trips. The standalone
  setup, import, RNG, entropy and reseed rows check API status, and D3
  implies all enabled checks passed. This is distinct from independent
  ML-KEM/ML-DSA vector conformance. Prior host fixture tests do not prove
  on-target conformance. Record those limits in manuscript tables.
- E17 and R04 use the report KDF, AEAD and signature path with in-memory
  report sequence state. The operation excludes NVS, sensor processing,
  submission, radio and server. Recipient-side primitive measurements use
  the app-core DK harness and are never attributed to integrated firmware.
  DRBG reseeding is explicitly supplied with fresh seed bytes **before**
  D2. Hardware entropy API timing has its own row.
- **Cold** results are the D0 setup totals and first witnessed D2 after boot.
  **Warm** summaries exclude the first D2 pulse. Because setup already
  initializes the contexts and generates fixture keys, the first D2 pulse
  is not a measure of library initialization from empty state. E16 measures
  one repeated public matrix expansion. R02 versus R01 isolates actual
  imported-matrix population relative to enabling the flag only. R02 versus
  E03 compares the full change against standard C. ML-DSA matrix expansion
  is included in library work and has no independent gate.
- Optional stack diagnostics use a separate `-Diagnostic` build of the
  same row, with UART and stack pattern instrumentation enabled. Run it
  only on programming/diagnostic power with the measurement supply
  disconnected. Copy the reported unused stack value. Store
  `{"stack_used_bytes": N}` as `diagnostic.json` in the corresponding
  run folder, using configured main stack bytes minus unused bytes, and
  attach the console log and diagnostic build metadata. The additional
  UART and stack instrumentation change the run and its current.
- No measured price for pre-main software initialization, individual
  clock transitions, internal flash transactions, DSA matrix work, or
  short sub-sample primitives can be inferred from the D2 pulses. The
  rail is the application-side DK supply boundary and includes any
  remaining powered support circuitry on that rail. The idle subtraction
  estimates energy above steady idle, not a component-level energy split.

## 4. Aggregate and publish

```powershell
py -3.12 measurement/mcu_bench_session.py aggregate
```

`build/mcu-bench-session/results.csv` and `results.json` contain one row per
capture, with validity and confirmed failed-operation information where
observable, idle and warm active current and power, peak current, first
operation energy, initialization energy, flash and RAM from map symbols,
optional diagnostic stack usage, and means, medians, standard deviations,
P95s and maxima for gross and incremental energy and latency. The aggregate
creates energy and latency plots. See the per-operation CSV for within-run
distributions and resolution flags. Keep invalid rows and give the reason,
rather than dropping them from the experimental record.

Improvements are paired by replicate ID, firmware, source digest, boundary,
hardware and voltage. The estimated setup-plus-first break-even uses
`1 + ceil(max(0, delta(D0 + first operation)) / warm gross energy saved)`
when the warm difference is positive. D0 contains unrelated fixture work,
so treat that number as a **whole-setup estimate**, not a precise cost of
the ML-KEM adapter. For an adapter-only estimate, divide E16 expansion
energy by the R01–R02 mean warm energy saving and round up if the difference
is positive. Show uncertainty from independent captures. If savings are
within noise or the comparison is unresolved, leave break-even blank.
Capture-level replicates are the independent experimental units.

## 5. Lab time and workload

| Session scope | Distinct builds | Flashes | Target captures | Hands-on allowance |
|---|---:|---:|---:|---|
| Essential first pass | 22 | 22 | 22 | 2–3 hours including setup, connector changes and analysis |
| Essential with the seven repeated rows | 22 | 22 | 36 | 2.5–4 hours |
| Add all MCU variants | 27 | 27 | 41 with repeats above | 3.5–5 hours |
| Stack or clock diagnostics | Add one build/flash per diagnostic configuration | Same as builds | Separate diagnostic logs | Add 5–10 minutes each |

Allow two extra instrument checks for zero/load calibration and reserve time
for a rerun after a missed final marker. Cold NCS configure/builds can dominate
if done serially during bench time. Start building as many planned rows as
practical before connecting the measurement setup. No physical results are
contained in this runbook.
