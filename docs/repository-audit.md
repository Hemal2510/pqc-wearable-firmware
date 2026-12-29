# Repository audit and branch directory

The baseline table records the branch tips inspected before documentation changes. The GitHub branch links in the [project README](../README.md) show current tips for published branches. Each research branch retains its own firmware and procedures.

| Ref at audit | Reference lineage | Upstream at audit | Scope, evidence and remaining work |
|---|---|---|---|
| `main` · `6670f8e` | Baseline single-device firmware | `origin/main`, aligned | MAX30102, MCU cryptography, BLE and Python console. Historical prototype bring-up; current quick-start verification is build-only. |
| `measurement` · `ea52d66` | `main` at `6670f8e` | `origin/measurement`, aligned | PPK2 capture, GPIO gates and lifecycle markers. Requires DK, PPK2 and Python measurement dependencies. Integrated power qualification remains open. |
| `power-optimization` · `2d280e9` | Measurement reference `ea52d66`; power planning `d1d1b07` | `origin/power-optimization`, 13 ahead | Isolated MCU primitive, residency and compiler/clock characterization. Sensor and FPGA are disconnected. Independent repeats and exact dependency reconstruction remain open. |
| `fpga-optimization` · `0ea205a` | Historical SPI bring-up lineage | Remote branch aligned; no local upstream | OrangeCrab resident encapsulation, RTL regressions and archived B0–B5 hardware latency measurements. FPGA rail energy and wearable integration require separate qualification. |
| `fpga-spi-bringup` · `cbcb085` | Optical BLE firmware at `77b351e` | `origin/fpga-spi-bringup` at `b63f0fe`, two ahead | Historical 250 kHz DK/OrangeCrab SPI measurements and FPGA NTT/INTT hook. The published branch includes subsequent patch portability work. |
| `backup-burst-spi` · `b63f0fe` | SPI bring-up | Local backup at the published SPI tip | Snapshot of SPI experiments and toolchain portability. Use the published SPI branch for this revision. |
| `fpga-optimization-wip` · `5e09309` | Historical SPI experiments | Local WIP | SPI clock sweep and experimental FPGA changes. Use the FPGA optimization branch for the curated hardware evidence. No distinct validation milestone established here. |
| `wearable-fpga-integration` · `e9420f5` | `fpga-optimization` at `0ea205a`, plus power profiles | Local branch at audit | Matched MCU and B5 optical wearable builds, SPI fallback and durable replay checks. Physical integrated comparison pending. |
| `multi-device` · `0a1a409` | Baseline single-device line | Remote branch aligned; no local upstream | Historical gateway-scheduled two-wearable prototype with local dashboard. Offline fixtures; physical simultaneous reporting pending. |
| `multi-device-integration` · `6af47f3` | Wearable integration lineage, referencing historical multi-device architecture | Local branch at audit | Independent cadence, per-link assembly, enrolled identities and SQLite acceptance. Uses DKs, MAX30102s, Python gateway and optional PPK2. Physical fleet validation pending. |

## Evidence and Git hygiene

Generated build directories, raw instrument captures and transient JSONL output remain workspace artifacts. Preserve the tracked FPGA reproduction packages, board bring-up binaries and logs until their use and provenance have been assessed. Existing branches contain overlapping historical READMEs and differing server and firmware workflows. Follow each branch's linked reproduction guide.

The audit found an FPGA history PDF and vector figures on `fpga-optimization`. The bench results for the MCU are in the power branch evidence directory. Treat the FPGA report and isolated MCU results as separate experiments. The historical FPGA benchmark tags already exist on GitHub. The preliminary MCU milestone belongs at the measured firmware commit, while the publication artifacts live in later documentation commits.

Pending research includes repeating the MCU energy measurements, validating multiple devices physically, extending MCU and FPGA efficiency studies, qualifying complete wearable power and building the manuscript's literature comparison.
