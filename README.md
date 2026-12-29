# PQC Wearable Firmware

This research prototype acquires optical pulse readings on an nRF5340 and sends signed, encrypted reports to a BLE gateway. It studies the latency, energy and memory costs of post-quantum communication on resource-constrained wearable hardware, including applications where physiological data must remain private over long periods.

The baseline is a single-device prototype. Separate branches study PPK2 measurement, MCU optimization, OrangeCrab FPGA offload and concurrent wearable reporting. The preliminary MCU measurements cover isolated operations. Independent repeats, integrated multi-device validation and the wearable's below-5-mW target remain open.

## System architecture

```mermaid
flowchart LR
    Sensor["MAX30102 optical samples"] --> MCU["nRF5340 · acquisition and report framing"]
    MCU --> KEM["ML-KEM-768 encapsulation"]
    KEM <-. "optional SPI offload" .-> FPGA["OrangeCrab FPGA"]
    KEM --> KDF["HKDF-SHA256"]
    MCU --> Sign["ML-DSA-65 signing"]
    KDF --> AEAD["ChaCha20-Poly1305 encryption"]
    Sign --> BLE["BLE report transport"]
    AEAD --> BLE
    BLE --> Gateway["Gateway · decapsulation, signature and AEAD verification"]
    Gateway --> Replay["Per-device replay state"]
    Replay --> View["Console or browser dashboard"]
```

The MCU-only path runs wolfCrypt on the Cortex-M33. The FPGA integration branch can offload encapsulation through SPI and retains the MCU path for fallback, signing, key derivation, encryption and BLE. The multi-device integration branch enrolls device identities, verifies reports and commits replay state together with accepted readings before showing them in the dashboard. Main supplies the single-device console. The browser dashboard and durable multi-device gateway live on their research branches.

## Research branches

| Branch | Purpose | Validation | Guide |
|---|---|---|---|
| [`main`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/main) | Baseline optical BLE prototype | Reported single-device bring-up | [README.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/main/README.md) |
| [`measurement`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/measurement) | Gated wearable and PPK2 reference workflows | Capture procedures and host tests | [README.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/measurement/measurement/README.md) |
| [`power-optimization`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/power-optimization) | Isolated MCU operations, residency and build variants | Preliminary 27-configuration characterization, three unresolved captures retained | [MCU_BENCH_RUNBOOK.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/power-optimization/measurement/MCU_BENCH_RUNBOOK.md) |
| [`fpga-optimization`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/fpga-optimization) | OrangeCrab RTL, SPI and resident encapsulation | Historical physical B0–B5 latency benchmarks | [fpga-benchmark-report.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/fpga-optimization/docs/fpga-benchmark-report.md) |
| [`fpga-spi-bringup`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/fpga-spi-bringup) | Historical SPI transport and wolfSSL hook | Recorded early FPGA/MCU bring-up | [README.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/fpga-spi-bringup/README.md) |
| [`wearable-fpga-integration`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/wearable-fpga-integration) | Single-device wearable with optional B5 FPGA encapsulation | Offline builds and tests recorded, physical integrated qualification pending | [wearable-integration.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/wearable-fpga-integration/docs/wearable-integration.md) |
| [`multi-device`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/multi-device) | Historical two-watch scheduling and browser dashboard | Offline fixtures, physical qualification pending | [MULTI_DEVICE.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/multi-device/app/server/MULTI_DEVICE.md) |
| [`multi-device-integration`](https://github.com/Hemal2510/pqc-wearable-firmware/tree/multi-device-integration) | Independent watch cadence and durable multi-device gateway | Offline fixtures, physical qualification pending | [multi-device-integration.md](https://github.com/Hemal2510/pqc-wearable-firmware/blob/multi-device-integration/docs/multi-device-integration.md) |

See the [repository audit](docs/repository-audit.md) for historical and backup branches, lineage and the publication baseline.

## Preliminary MCU results

| Isolated operation | Reference mean | Resident mean | Reduction |
|---|---:|---:|---:|
| ML-KEM-768 encapsulation | 173.93 µJ | 93.64 µJ | 46.16% |
| ML-DSA-65 signing | 1,674.07 µJ | 1,178.73 µJ | 29.59% |
| Report cryptography | 1,768.82 µJ | 1,179.52 µJ | 33.32% |

Gross warm-operation means were measured at the application-side nRF5340 DK rail with 3.000 V recorded in the analysis. The reference is this project's controlled pre-residency implementation. Both PQC parameter sets retain security category 3. The isolated report workload excludes sensing, NVS, radio and gateway processing.

[Results, graphs and evidence inventory](https://github.com/Hemal2510/pqc-wearable-firmware/blob/power-optimization/research/mcu/README.md) · [All 27 experiments](https://github.com/Hemal2510/pqc-wearable-firmware/blob/power-optimization/research/mcu/experiment-commands.md) · [Measured firmware tag](https://github.com/Hemal2510/pqc-wearable-firmware/tree/mcu-energy-27-preliminary) · [Literature and comparison boundaries](docs/benchmark-context.md)

## Repository layout

```text
app/
  boards/       nRF5340 pin and peripheral overlays
  include/      Firmware module interfaces
  src/          Sensor acquisition, cryptography, BLE and hardware interfaces
  server/       Python BLE central and console
  prj.conf      Application configuration
  sysbuild.conf Network-core HCI IPC configuration
  west.yml      wolfSSL source reference
fpga/
  rtl/          SPI, polynomial arithmetic and NTT RTL
  scripts/      Vector generation
  tb/           RTL testbenches
  tests/        Board bring-up examples and archived outputs
docs/           Branch directory and benchmark context
```

`measurement/` holds capture tools and tests on the measurement and power branches. The power branch adds `research/mcu/` for preliminary results. FPGA benchmark evidence and the FPGA research PDF live in `research/fpga/` on `fpga-optimization`. The multi-device branches add dashboard files under `app/server/`.

## Baseline quick start

Use an nRF5340 DK, a MAX30102 breakout for optical readings, a debug USB cable and a computer with BLE. Use the DK Arduino I²C interface (P1.02 SDA, P1.03 SCL), common ground and breakout-compatible supply and pull-ups. The overlay expects address `0x57`. Use NCS **2.9.3** and its Nordic toolchain bundle `b620d30767` (Zephyr SDK 0.17.0). The bench evidence uses wolfSSL **5.9.1**. Main expects an external `wolfssl/` source tree beside `app/`. The historical main west manifest uses a floating source reference. Record the source revision or digest of your build. The MCU measurements use the separate dependency fingerprint in the power branch results.

From a configured Nordic SDK PowerShell terminal:

```powershell
git clone --branch main https://github.com/Hemal2510/pqc-wearable-firmware.git
cd pqc-wearable-firmware
git init wolfssl
git -C wolfssl -c core.autocrlf=false fetch --depth 1 https://github.com/wolfSSL/wolfssl.git dd6da70d395a0cb26446326f329678fe3bfb212c
git -C wolfssl -c core.autocrlf=false checkout --detach FETCH_HEAD
west build --sysbuild -b nrf5340dk/nrf5340/cpuapp -d build/wearable app
west flash -d build/wearable
py -3.12 -m pip install bleak kyber-py cryptography dilithium-py
py -3.12 app/server/server.py
```

Use a controlled first pairing. With stable finger contact, require a valid signature and authentic ChaCha20-Poly1305 tag in the server output, plus advancing accepted reports. The main console can accept reports while its optional signature verifier is absent, so confirm that the verifier is installed and reports successful checks. Use the integration guide below for a gateway with enforced signature verification and durable replay state.

- **MCU characterization.** Use a Nordic PPK2, matching measurement leads, a DMM and a known calibration load. Follow the branch runbook for isolated programming and capture wiring.
- **FPGA acceleration.** Use a matching OrangeCrab ECP5 board, SPI wiring, Yosys, nextpnr-ecp5, Project Trellis and DFU tooling. Use the exact image and programming sequence in the branch guides. [FPGA setup and programming](https://github.com/Hemal2510/pqc-wearable-firmware/blob/fpga-optimization/docs/fpga-physical-testing.md) · [Wearable integration](https://github.com/Hemal2510/pqc-wearable-firmware/blob/wearable-fpga-integration/docs/wearable-integration.md)
- **Browser dashboard.** Install the branch's Python requirements, enroll the DKs, and run the gateway with its dashboard enabled. [Gateway and dashboard setup](https://github.com/Hemal2510/pqc-wearable-firmware/blob/multi-device-integration/docs/multi-device-integration.md)
