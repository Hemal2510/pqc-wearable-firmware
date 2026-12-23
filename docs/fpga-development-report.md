# FPGA development and offline verification

The development branch is `fpga-optimization`. Historical hardware evidence remains attached to the original v4 commits. No board was programmed or operated during this development run. The routed 12 MHz image is the conservative first bench target. The routed 24 MHz image is the performance candidate.

## Architecture

Before this work, wolfSSL replaced individual transforms with a full polynomial exchange. v4 used one SPI frame per coefficient. The v5 experiment added bursts but allowed incomplete uploads to remain usable and used logic for coefficient storage.

```mermaid
flowchart LR
  A[wolfSSL transform] --> B[MCU normalization]
  B --> C[SPI upload]
  C --> D[One in-place polynomial in logic]
  D --> E[Forward or inverse NTT]
  E --> F[SPI download]
  F --> G[MCU product and accumulation]
```

The revised protocol validates command framing and operands, and each mutating frame carries a sequence and CRC. The four-slot design holds coefficients in two parity-banked EBRs. Any radix-2 butterfly changes one coefficient-address bit, so its two operands always select opposite banks. Within a pair, reads and stores are sequenced. The optional wolfSSL boundary offloads the portable ML-KEM-768 K-PKE decrypt polynomial expression and keeps the accumulated product resident.

```mermaid
flowchart LR
  A[wolfSSL portable decrypt path] --> B[Upload one operand pair at a time]
  B --> C[Versioned SPI and validity checks]
  C --> D[Two EBR banks and four slots]
  D --> E[Transform, multiply and accumulate]
  E --> D
  D --> F[Inverse of resident accumulator]
  F --> G[One CRC-checked result download]
  G --> H[wolfSSL subtracts and recovers message]
```

The fused return is normal-domain. The wolfSSL pointwise inverse Montgomery factor and inverse-transform Montgomery factor cancel for this expression. Isolated inverse still applies the conversion required by wolfSSL. The MCU stages outputs and commits them only after a successful read and cleanup. This also covers the wolfSSL workspace where result and input can alias. Amplifying parallelism would require more memory bandwidth and DSPs. The current pipeline uses 21 of 28 DSPs, so one butterfly and staged polynomial arithmetic were selected.

## Milestones

| Revision or tag | Evidence |
|---|---|
| `fpga-v5-restored-offline` | Recovered sweep, corrected automatically staged wolfSSL patch, pinned SDK profile, repaired RTL benches, MCU sysbuild, routed legacy v5. |
| `fpga-v5-guarded-offline` | One-slot guarded transform, CRC and sequence checks, bounded FPGA command wait, serialized exchange, cleanup and fallback, MCU polling and optional asynchronous SPI/GPIO DONE builds. |
| `fpga-ebr-slots-offline` | Four slots in two inferred EBRs and routed 12 MHz implementation. |
| `fpga-resident-poly-offline` | Active multiply, add, MAC and chaining, schoolbook reference and optional fused wolfSSL firmware build. |
| `34d6020` | Staged DSP arithmetic, narrowed Barrett path, 24 MHz candidate, active-low reset release and physical BUSY marker. |
| `fpga-bench-ready-offline` | Final profiling and bench qualification package. |

The guarded link rejects bad status markers, stale sequences, inappropriate commands during execution, out-of-range coefficients, incomplete frames, and incorrect CRCs. Slot ownership and domains prevent an invalid result from being consumed. Reset invalidates and scrubs the four slots. On FPGA recovery failure, the firmware disables further offload. The integration benchmark requires nonzero, expected numbers of hardware calls and zero fallbacks. Sensitive data still traverses the board link during the optional offload. Treat both boards, physical interconnect and bitstream provisioning as part of the trusted prototype boundary.

## Resource and timing results

nextpnr-ecp5 v0.10-82, seed 1, router2, LFE5U-25F-6 CSFBGA285. The oscillator and core clock passed their constraints for all rows. The post-route core frequency describes internal paths. SPI input/output timing still requires physical qualification.

| Image | Packed combinational cells | FF | EBR | DSP | Core constraint and post-route result |
|---|---:|---:|---:|---:|---|
| Restored legacy v5 | 13,482 | 4,357 | 0 | 4 | 12 / 17.95 MHz |
| Guarded v5 | 14,112 | 4,480 | 0 | 4 | 12 / 18.48 MHz |
| Four-slot transform | 1,646 | 368 | 2 | 4 | 12 / 17.91 MHz |
| First resident coprocessor | 3,101 | 442 | 2 | 24 | 12 / 12.59 MHz |
| Bench 12 MHz | 2,853 | 444 | 2 | 20 | 12 / 14.65 MHz |
| Bench staged 24 MHz | 2,629 | 672 | 2 | 21 | 24 / 28.46 MHz |

An early staged build missed 24 MHz at 23.72 MHz. The critical path crossed Barrett reduction and butterfly writeback. The quotient approximation for all 24-bit products leaves a nonnegative remainder below twice the modulus. Retaining its exact low 13 bits and doing one correction removed unnecessary arithmetic. An exhaustive fixed-width model comparison covered all 16,777,216 input values. The actual RTL also passed the arithmetic regression.

## Offline verification and open checks

- The full 12 MHz suite covers 16 benches, including arithmetic, RAM and bank conflicts, the legacy and guarded SPI tops, independent forward and inverse vectors, interrupted and invalid frames, and the resident chain. The staged 24 MHz whole-top suite covers independent transforms and resident arithmetic at simulated 4 MHz guarded SPI. It compares chained multiply and MAC output to schoolbook negacyclic multiplication.
- The Nordic SDK was used to build the polling benchmark, the fused/asynchronous benchmark and the wearable profile. The wolfSSL benchmark firmware compares three deterministic trials, including valid and implicit-rejection decapsulation. Those firmware tests require the physical link to run. Firmware build success and FPGA RTL simulation are the evidence available today.
- On-board pin and CS timing, true clock tolerance, full ML-KEM interoperability, asynchronous SPIM completion, DONE GPIO operation, sustained error rate and wearable BLE acceptance are open. The lab benchmark compares against the pinned software implementation. Independent NIST API vector and significant repeated board testing remain qualification tasks.
- The 12 MHz image allows a diagnostic request up to 2 MHz, and the 24 MHz image adds a simulated 4 MHz candidate. The default is 250 kHz. There is no SCLK-clocked FIFO, coefficient packing, or overlapping DMA with computation in this revision. The measured traffic and dual-bank budget favor improving operation boundaries before adding those mechanisms. The Zephyr async build waits for the SPIM callback before releasing the transfer buffer. FPGA command wait and recovery have separate time bounds.

## Performance model

The historical v4 load/read measured about 94 ms at 250 kHz. A guarded isolated exchange clocks 519 bytes to upload and 518 bytes to read. That is 33.18 ms of serialization at 250 kHz, 4.15 ms at 2 MHz, and 2.07 ms at 4 MHz, before command, status, scrub or MCU costs. Against the historical 0.607 ms MCU plain-C transform, isolated offload remains a poor break-even candidate.

Simulation measured core BUSY in fabric cycles. Forward/inverse are 1,795/2,307 cycles at 12 MHz, about 150/192 us, and 2,691/3,459 cycles at 24 MHz, about 112/144 us. The staged core therefore cuts the modeled transform time by about 25%. Multiply or MAC takes 512 cycles at 12 MHz and 896 cycles at 24 MHz, about 43 and 37 us respectively.

The fused decrypt expression uses six uploads and one read, 3,632 data-frame bytes. Four isolated NTT/INTT exchanges in that expression use 4,148 data-frame bytes and run the intervening products on the MCU. The payload difference alone is about 2.06 ms at 2 MHz or 1.03 ms at 4 MHz. Fusing also reduces cleanup exchanges and introduces three FPGA product commands. The benchmark must measure all of these terms before any end-to-end speed claim.

TIMER2 provides a 1 MHz timestamp for firmware phases, with the Zephyr system counter as a reported fallback. Bridge telemetry reports preparation/CRC, SPI, upload, RUN submission, first correlated status, wait, readback, decode and cleanup. The API benchmark reports complete operation time and time outside its hooks. The SPI and subphase counters overlap. Use BUSY and DONE on a logic analyzer to measure actual FPGA acceptance and computation independent of the MCU status round trips. The report counts frames, bytes, completed operation types, faults and recoveries. Automated retry is zero in this revision.

Energy optimization is deferred. The profiling timer and LEDs are bench conditions to record in future rail measurements.

See [build instructions](fpga-development.md), [wire protocol](fpga-protocol.md) and [the bench procedure](fpga-physical-testing.md).
