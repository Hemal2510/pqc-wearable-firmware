# Resident ML-KEM-768 implementation and qualification

## Evidence and milestone status

The seven-experiment checkpoint is `fpga-seven-experiment-baseline` at `5cfef65367736b22198d77c9a9224c8feeae5d4a`. The archive retains the B0 firmware, candidate CS11 FPGA images, archived input source, matched build fragments, original simulation and route output, a Git source snapshot and file hashes. The B0 app HEX is the Experiment 7 archived output, which used Zephyr-managed CS and a forced 25 µs gap. The development checkpoint used manual CS with a 5 µs gap. B2–B5 use the development CS path. Compare the B0 and B2 bus traces before attributing their timing difference to CRC or conversion alone.

The staged Experiment 7 wolfSSL executes six mathematical NTTs in keygen. Three secret transforms take the FPGA hook. The three error transforms use `mlkem_ntt_add_to` on the MCU and are fused with addition. This makes the isolated keygen minimum three exchanges, 3,201 bytes and 0.336 ms simulated compute at 24 MHz. The supplied median remains the reported historical measurement.

Raw trial UART series, exact trial-level image associations, the Experiment 2 rate sweep outcomes and complete on-board clock/analyzer records were unavailable. For Experiment 4 there are 2 MHz fused and 4 MHz isolated artifacts. The archived files establish their configuration and SHA-256, and a later capture manifest must establish which images the reported medians represent. The CS11 image is independently identified as site A8 from nextpnr and the device package mapping.

| Profile | Implementation and purpose |
|---|---|
| B0 | Archived Experiment 7 app/network firmware and 24 MHz CS11 protocol-1 FPGA candidate. Same archived app digest as its sysbuild's merged HEX. |
| B1-size, B1-speed | MCU-only paired benchmark, with cold key decode/hash and matrix preparation separate from per-call work. Retains a transposed matrix and decoded public key with no per-call matrix copy. Applies the same fresh random input to candidate and control for equality. Imports a second key in the same boot. Includes optional production MCU context persistence and NVS invalidation under the cache configuration. The benchmark profiles are separate from normal reporting. |
| B2 | Protocol-1 firmware keeps the Experiment 7 fused decrypt scope. Uses a branchless CRC byte update and verified reciprocal reduction, packs directly from signed input, stages verified output, and removes redundant full-polynomial scratch wipes. Profiles LOAD acknowledgement and commit/wipe separately. The synchronous Zephyr nRF SPIM path uses a frame-length-based deadline plus 10 ms tolerance and aborts by uninitializing the peripheral before buffers can be released. |
| B3 | Protocol-2 MCU/FPGA matrix sequence. Uses packed 12-bit data, 19 slots and one butterfly. The MCU generates noise, hashes and compresses. Public operands are sent afresh for each candidate operation. |
| B4 | Same protocol-2 FPGA engine with public matrix and decoded key retained across jobs. CLEAN scrubs work slots and preserves public slots. A changed public-key hash causes full invalidation and reprovisioning. |
| B5 | Protocol-3 candidate performs G, SHAKE256 PRF, CBD, all encapsulation polynomial arithmetic and compression/encoding in hardware. The MCU validates the key, prepares and loads public operands and H(ek) at cold setup, and generates 32 fresh random bytes per invocation. The FPGA returns exactly 1,088 ciphertext bytes and 32 shared-secret bytes. Host copies the validated output only once cleanup succeeds. |

## Verification

- The complete existing 24 MHz RTL regression suite and exhaustive 24-bit Barrett model passed. The new packed matrix and full protocol regressions check independent NIST-derived fixtures at 4 MHz simulated SPI. The sponge regression checks all four supported FIPS 202 modes against Python's reference hashing, including full-block padding and continued XOF output.
- The matrix regression checks exact inverses for all four dot products, warm reuse, replacement, corrupted upload, stale reads and reset. Propagating those reference dot products through independent encoding also matched the selected NIST ciphertexts and secrets.
- The full regression checks the complete warm KEM response byte for byte for two NIST ACVP keys. It also checks repeat jobs, a malformed command, stale read correlation, in-flight abort, replacement, reset, response zeroization, error-sample RAM zeroization and a full scan of all work coefficient slots after CLEAN. The repeated deterministic input exists only in RTL verification.
- Host KATs run the pinned wolfSSL baseline, the patched public cache and two injected accelerator-failure configurations. Each config passed the 80 ML-KEM-768 corpus cases, including key generation, encapsulation, valid and implicit-rejection decapsulation, and key checks. Both failure configurations exercised 25 successful software fallbacks with exact known answers. The test validates the API and fallback path without emulating an nRF5340. [NIST ACVP corpus](https://github.com/usnistgov/ACVP-Server/tree/master/gen-val/json-files)
- A native test exhaustively checked the firmware CRC update over every 16-bit state and input byte. It also checked normalization of all signed 16-bit inputs and inverse Montgomery conversion of all canonical residues.

## 4 MHz analytical budget

Wire and frame counts below include fixed framing and the minimum status count where applicable. Busy and scrub polling add six bytes and one frame per extra status, and polling clocks can overlap the core. B4 and B5 cold rows assume an initially empty cache. A key replacement additionally sends RESET and polls for full scrub. None of these budgets measure wall latency.

| Profile and path | Payload bytes | Minimum wire bytes / frames | Ideal wire, ms | Simulated BUSY, ms |
|---|---:|---:|---:|---:|
| B0 keygen | 3,072 | 3,201 / 21 | 6.402 | 0.336 |
| B0 encapsulation, supplied trial | 7,168 | 7,511 / 56 observed by firmware | 15.022 | 0.913 |
| B0 decapsulation, supplied trial | 10,752 | 11,311 / 89 observed by firmware | 22.622 | 1.505 |
| B1 anytime | 0 | 0 / 0 | 0 | 0 |
| B2 keygen | 3,072 | 3,201 / 21 | 6.402 | 0.336 |
| B2 encapsulation | 7,168 | 7,469 / 49 | 14.938 | 0.913 |
| B2 fused decapsulation | 10,752 | 11,245 / 78 | 22.490 | 1.505 |
| B3 encapsulation or B4 cold | 7,296 | 7,539 / 38 | 15.078 | 1.364 |
| B4 warm encapsulation | 2,688 | 2,775 / 14 | 5.550 | 1.364 |
| B5 cold-cache add-on | 4,640 | 4,806 / 26 | 9.612 | 0 |
| B5 warm encapsulation | 1,152 | 1,178 / 5 | 2.356 | 3.700 |

B3 has little opportunity to beat the cached MCU because it spends about 15.1 ms on link serialization before MCU work. For B4 warm, 5.55 ms wire plus 1.36 ms BUSY is approximately 6.9 ms, before RNG, hashing, noise, packing, dispatch and cleanup. B5 warm starts at approximately 6.06 ms from wire and BUSY combined. An illustrative 0.5–2.0 ms for MCU and protocol costs gives about 6.6–8.1 ms, prior to external scheduling variation. The cold FPGA upload adds at least 9.6 ms, separate from the MCU matrix preparation. The optimized MCU time and the FPGA break-even reporting frequency require the physical measurements. No measured improvement is claimed.

The link is within the trusted research boundary. The server key import validates canonical encoding and caches public data only. In the wearable application, initial pairing remains its existing trust-on-first-use flow. The public-cache benchmark does not simulate an authenticated installation, radio traffic, or live key replacement. The FPGA does not independently identify the server. B5 retains no decapsulation key and performs no key generation or decapsulation. The command boundary deliberately keeps the device RNG and policy on the MCU.

## Routed resources and artifacts

| Profile | Packed COMB | FF | EBR | DSP | Final core timing |
|---|---:|---:|---:|---:|---|
| B0 and B2, archived CS11 protocol 1 | 2,629 | 672 | 2 | 21 | 30.07 MHz at a 24 MHz constraint |
| B3 and B4, release CS11 protocol 2 | 3,555 | 792 | 6 | 21 | 28.09 MHz at a 24 MHz constraint |
| B5, release CS11 protocol 3 | 10,035 | 3,208 | 8 | 21 | 26.41 MHz at a 24 MHz constraint |

For B0/B2 use the exact archived protocol-1 CS11 design. B1 requires only the nRF5340 app and network images. Each packaged profile carries its compatible MCU files under the same directory, with the FPGA raw bitstream and suffixed DFU where applicable. The package manifest is the source of exact firmware and FPGA hashes. The 48 MHz oscillator and internal 24 MHz constraints are distinct from external SPI timing. [Ordered bench procedure](fpga-resident-benchmark.md)

B5 uses a shared 64-bit Keccak lane datapath. The release simulation logged 88,808 warm BUSY cycles at 24 MHz. The wider permutation candidates were stopped during routing after congestion persisted. The release passed routing and was packaged for physical qualification.
