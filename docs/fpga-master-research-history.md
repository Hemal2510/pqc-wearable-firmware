# FPGA-assisted ML-KEM-768 for a secure wearable

## Research history and evidence boundary

This report follows the FPGA work from the first host bridge through the B5 resident-key encapsulator. Two campaigns are distinguished throughout. **Experiment 1–7** refers to the original SPI and transform campaign. **B0–B5** refers to the later seven-profile comparison, with two B1 builds. Earlier **T1–T6** were FPGA bring-up tests. A passed build, simulation or timing constraint does not establish a physical measurement.

The repository's historical v4 summary reports a 678 ms encapsulation. The later Experiment 7 summary gives 45.34 ms. The experimenter reported 7.283 ms for warm B5 and 7.53 ms for the optimized MCU, a difference of 0.247 ms (3.3% of the reported MCU value). B5 was reported to pass physical testing along with the six other profiles. The raw boot traces, aggregation rules and matching B1 variant are pending. Only the offline simulation and routing figures below were independently reconstructed from the release evidence.

[Reproduction guide](../research/fpga/README.md) · [B0–B5 experimental report](fpga-benchmark-report.md) · [Implementation report](fpga-resident-implementation.md) · [B5 audit](fpga-b5-optimization-audit.md) · [Formal report](../research/fpga/history/report.pdf)

## Original research objective and starting point

The project explores post-quantum sensor reporting on the nRF5340. The wearable acquires MAX30102 data, exchanges data over BLE, and uses wolfSSL for ML-KEM-768 and ML-DSA-65. Early integration also explored DTLS 1.3 over BLE and session resumption. The later packet path imports the pinned server key, encapsulates, derives a symmetric key and protects/signs the outgoing report. The companion nRF network core handles HCI IPC, while the application core handles sensor, crypto and policy. The initial FPGA idea was to replace expensive modular operations with programmable logic while preserving the MCU's software control and interoperability. Reducing KEM latency and MCU active time were engineering objectives. The repository also preserves a later MCU energy reference, but an initial numeric energy target or measured energy advantage of FPGA offload is not documented. References include `ff31f46`, `95b0629`, `57ad2ce`, `b3dc583`, `77b351e`, `036496a`, and tag `mcu-energy-baseline`.

![Functional partition by generation](../research/fpga/history/figures/evolution.svg)

## Arithmetic and first-generation architecture

ML-KEM-768 uses three polynomials in each vector over $R_q=\mathbb Z_{3329}[X]/(X^{256}+1)$. A seven-layer transform uses 896 butterflies per polynomial. For a twiddle $\zeta$, a forward butterfly maps $(a,b)$ to $(a+\zeta b,a-\zeta b)\pmod q$. The inverse uses the reverse schedule and the scaling factor $128^{-1}\equiv3303\pmod{3329}$. The transform-domain ring breaks into 128 quadratic products. For a pair reduced modulo $X^2-\gamma$, the product is $(a_0b_0+\gamma a_1b_1,a_0b_1+a_1b_0)\pmod q$. Barrett-style reduction avoids a general divider by using a reciprocal approximation and correction. Software hook conversions reconcile wolfSSL's inverse Montgomery scaling with FPGA normal-domain coefficients. [FIPS 203](https://csrc.nist.gov/pubs/fips/203/final)

The first RTL progression built modular reduction, multiplication, add/subtract, butterfly, twiddle ROM, dual-port coefficient RAM and an address generator controlled by an FSM. Both coefficients of an in-place butterfly are read and replaced in memory. The top wrapped this datapath in an SPI slave. The address generator advanced only on controller request. A separate base-case polynomial engine was tested in July. Its existence does not imply that v4 wolfSSL used FPGA products. In that integration the FPGA executed hooked NTT/INTT calls while matrix expansion, SHAKE, products, accumulation, encoding and KEM orchestration remained on the MCU. See `fpga/rtl/{math,memory,control}`, the historical `ntt_core.v`, and `patches/wc_mlkem_poly_fpga_hook.patch`.

At the October v4 checkpoint the 48 MHz board oscillator was divided to 12 MHz. Each coefficient used its own mode-0 SPI command frame at 250 kHz for the baseline bench. An isolated transform required 256 writes, a start command, DONE/status checking and 256 reads. The journal reports roughly 47 ms each to upload and retrieve a polynomial, around 0.3 ms for core plus poll, and around 607 µs for the reference MCU transform. The narrow arithmetic comparison suggested a possible gain. The transaction boundary consumed roughly two orders of magnitude more time than the local transform. v4 also added an inverse path, reset startup, DONE handling and LED diagnostics. Bring-up with T1–T6 is recorded in `32b209d` and tag `fpga-t1-t6-pass`; full byte-exact KEM comparison is reported in `cbcb085` tagged `opt-baseline`.

## Original physical campaign

Published names recoverable in the archive are **Experiment 1** through **Experiment 7**. Descriptors below summarize the recorded question, rather than renaming the experiments. Timings are milliseconds in keygen / encaps / decaps order. Build fragments, images, simulations and the Experiment 3 UART capture script remain under the local `build-fpga-bench-run` archive. The baseline notes are at `docs/opt_results.md` in Git. A complete source/result pairing and individual pass/fail cannot be independently assigned from a build artifact.

| Experiment | Question and expected effect | Configuration and method evidence | Reported medians | Outcome and decision |
|---|---|---|---:|---|
| 1 | Can bursting remove per-coefficient dispatch? | 250 kHz burst step in the optimization log; same-rate comparison intended. | 122.00 / 270.32 / 420.47 | Reported decline versus v4 supports batching. Raw case and PASS records pending. Long wire time remained. |
| 2 | What clock rates sustain valid transactions? | Diagnostic sweep firmware and build log; code requests 250/500 kHz and 1/2/4 MHz. | — | No per-rate outcome or hardware-margin trace recovered. Do not infer a passing maximum. |
| 3 | Does 2 MHz improve the isolated path? | 2 MHz polling with fused decrypt disabled. Capture script records reset output and complete UART boots at 115200 baud. | 32.80 / 61.68 / 92.50 | Reported gain supports clock improvement. Raw boots and exact FPGA identity pending. |
| 4 | Can a staged 24 MHz image support a 4 MHz candidate? | Archived 4 MHz isolated polling fragment, 24 MHz routing and guarded SPI simulation; also a distinct 2 MHz fused fragment. | 26.13 / 45.70 / 67.54 | Faster 4 MHz attribution is provisional. The 2 MHz candidate must not be silently pooled with it. CS11 evidence changes physical CS from pad 1 to pad 11. |
| 5 | Does retaining the decrypt accumulator save boundary crossings? | 4 MHz polling, resident fused decrypt; archived arithmetic/chain simulation. | 26.10 / 45.63 / 64.25 | Reported change concentrates in decapsulation, as expected from that hook. Encapsulation remained isolated. |
| 6 | Does EasyDMA callback plus DONE reduce host waiting? | 4 MHz fused async/DONE profile and an A0-named artifact. | 26.05 / 45.59 / 64.20 | Reported differences are small. Missing UART wake counts and physical DONE evidence prevent attribution. |
| 7 | Does polling with async SPIM preserve correctness and latency? | 4 MHz, fused async, DONE disabled, archived driver-managed CS and forced 25 µs gap. | 25.98 / 45.34 / 63.80 | Firmware reconstructs 7,511/11,311 bytes for encaps/decaps in supplied trial 1. Raw distribution and full trial pairing pending. Becomes the exact B0 replay. |

The uncached MCU comparison reported 13.330 / 15.760 / 20.482 ms. These are later same-project estimates, distinct from the earlier rounded v4 software reference. No independently recoverable trial distribution supports box plots, variance or a claim that async beat polling.

![Reported historical latencies with missing sweep](../research/fpga/history/figures/historical.svg)

## Why the partition changed

Experiment 7's 56 encapsulation frames comprise 7 LOAD (519 B), 7 RUN (8 B), 7 READ (518 B), 7 RESET (4 B) and 28 STATUS (6 B). Decapsulation used 89 frames and 11,311 bytes. The wire floors at 4 MHz are 15.022 and 22.622 ms. An ordinary encapsulation's simulated three forward and four inverse transforms take only 0.913 ms in the 24 MHz routed design. Replacing the butterfly with a faster one would leave the repeated boundary crossings, CRC, packing, copies, dispatch and MCU arithmetic largely intact. Decapsulation exceeded its MCU reference on wire time alone.

Batching, faster SPI, packed coefficients, less polling, SIMD/parallel butterfly lanes, resident arithmetic and complete encapsulation were complementary options. The original planning notes mentioned ping-pong/full duplex. The archive does not establish a qualified implementation of that plan. Wide Keccak prototypes later passed simulations but runs were stopped during congested routing, motivating a compact shared-lane design. B3 demonstrates that moving an entire expression still leaves high link cost if its public matrix is repeatedly uploaded. B4 eliminates that repeat upload and B5 changes both the host compute partition and output representation. The dedicated DSP map is still 21 of 28, so making full use of current residency and ports was more useful for this stage than adding transform lanes.

## Chronological checkpoints

| Period / Git object | Prior problem, implemented response and outcome |
|---|---|
| June 2026, `cdede99` | Added interrupt-driven bridge and NTT accelerator host framework before the complete FPGA arithmetic bench. Presence of the interface is not a hardware pass. |
| July, `ab04be6`, `54174dd`, `db1dd17`, `c1f9de2` | Built modular primitives, butterflies and twiddle ROM and checked golden vectors. These were component tests. |
| July, `a4cfc4a`, `fd77cbc`, `63eb287` | Introduced dual-port RAM, controlled address sequencing and whole-forward FSM; controller comparison covered 256 coefficients. |
| July, `63cccb8`, `1c2e057`, `0def87b` | Fixed SPI output byte transitions, integrated top bench and verified a standalone base-case engine. |
| October, `4478c28`, `32b209d`, `cbcb085`, branch `fpga-spi-bringup` | Hardware bring-up, v4 inverse and DONE, then wolfSSL hook and byte-exact software comparison. Performance result redirects work to bus traffic. |
| November–December, `5e09309`, `a0a827f`, `651abb1` | Preserved burst sweep work and rebuilt integrated v5 regressions. A burst build alone does not verify interrupted upload safety. |
| `9a1c062`, `540a0a7` | Transactional validation, CRC/sequence checks, recovery, optional callback and DONE. Fewer accidental-state hazards; setup and scheduling still count. |
| `cd03faa`, `46fb591` | Four resident slots in two parity EBRs; extend transform service into multiply/add/MAC and fused decrypt. Slot validity and domains guard expression execution. |
| `34d6020`, `5cfef65` | Stage DSP operations and reduce Barrett critical path; close 24 MHz candidate and add timer/counter instrumentation. `fpga-seven-experiment-baseline` preserves this branch checkpoint. B0 archive preserves the distinct bench CS implementation. |
| `660a38f`, `4d5bce4`, branch `fpga-optimization` | MCU public cache, packed transport, 19 slots and sequenced expressions, then complete encapsulation with a compact Keccak. Release test/KATs and P&R are archived. `fpga-resident-encapsulation-offline` records the implementation. |
| `4a4affe`, `d014c9b`, `65d46b7` | Archive exact images, reproducibility records and optimization audit; independently selectable local and remote `fpga-bench-B*` refs. |

## B0–B5 profile comparison

| Profile | Controlled variation | Encapsulation evidence and boundary |
|---|---|---|
| B0 | Exact Experiment 7 HEX and protocol-1 FPGA | Legacy deterministic measurement; B0 physical replay PASS reported, new median unavailable. |
| B1-size | Cached MCU, size optimization | Retained immutable decoded peer coefficients, public hash and transposed matrix without per-call matrix copy. Separately logs import/hash, matrix preparation and warm KEM. |
| B1-speed | Same cache and workload, speed optimization | A fairer CPU competitor since it benefits from the same public-data reuse. 7.53 ms is a submitted optimized-MCU headline, branch/boot and B1 variant unverified. |
| B2 | Original arithmetic split and protocol-1 board | Folded CRC, bounded synchronous driver, direct normalized packing and verified staging. CS handling differs from B0; no isolated attribution. |
| B3 | Bulk matrix command; public operands fetched each job | Host performs G, CBD, adds errors and encodes. 7,539 bytes / 38 frames minimum. 32,737 BUSY cycles in simulation. |
| B4 | Same protocol-2 image with public matrix/vector residency | Cold roughly B3 wire volume; warm minimum 2,775 bytes / 14 frames. MCU still performs hashes and final encoding. |
| B5 | Protocol 3 and full warm KEM | Minimum 1,178 bytes / 5 frames. First fill adds at least 4,806 bytes / 26 frames before any replacement RESET. Warm 7.283 ms reported; no verified cold timing. |

B1–B5 use paired candidate/control inputs and two keys with 15 pairs per key. They time KEM separately from RNG and host key preparation. First B4/B5 operations include FPGA provisioning because it runs inside the bridge. B0/B2 are a separate three-trial deterministic benchmark of keygen, encapsulation, valid decapsulation and modified-ciphertext rejection. Compare like boundaries and retain tails. All seven PASS claims are experimenter-reported. The archive is enough for exact binary replay but does not certify electrical reliability or a sustained error rate.

![Protocol counts](../research/fpga/history/figures/wire.svg)

## B5 from key import to cleanup

The MCU validates and decodes $ek=\operatorname{Encode}_{12}(\hat t)\Vert\rho$, expands $\hat A^T$ with SHAKE128 and rejection sampling, and computes $H(ek)$ with SHA3-256. `wc_mlkem_public_cache.patch` stages the cache hooks; `app/src/mlkem_public_cache.c` handles import and `app/src/fpga_bridge.c` owns staging and the SPI transaction. The FPGA retains the 12 canonical NTT-domain polynomials and hash. Cold authorization and regeneration stay with the MCU. A changed key invalidates the previous FPGA association before reprovisioning.

For every warm job the MCU obtains fresh 32-byte $m$ from its RNG. The FPGA computes $(K,r)=G(m\Vert H(ek))$ with SHA3-512. Seven SHAKE256 invocations on $r\Vert\text{nonce}$ produce 128 bytes each. For $\eta=2$, the CBD coefficient is the difference of two two-bit population counts. The three $y$ polys occupy slots 0–2. Slots 7–15 retain $\hat A^T$, slots 16–18 retain $\hat t$, and slots 3–6 hold inverse results. `keccak_sponge.v` uses a shared 64-bit lane datapath, two synchronous lane stores and column/row passes for theta, rho/pi and chi/iota. It trades more cycles for lower placement pressure. `matrix_sequence.v` drives the existing arithmetic controller and its two parity banks rather than replicating butterfly engines.

$$u=\operatorname{INTT}(\hat A^T\circ\operatorname{NTT}(y))+e_1,\qquad
v=\operatorname{INTT}(\hat t^T\circ\operatorname{NTT}(y))+e_2+\operatorname{Decompress}_1(m).$$

Here $\circ$ includes base-case products and dot-product accumulation. For canonical $x$, $\operatorname{Compress}_d(x)=\lfloor(2^d x+1664)/3329\rfloor\bmod 2^d$. `warm_encap.v` uses a serial quotient and byte packer for the three 10-bit polys of $u$ (960 bytes) and the 4-bit $v$ (128 bytes). It returns 1,088 ciphertext bytes followed by 32 shared-secret bytes. `spi_poly.v` checks framed inputs and correlates status. Warm protocol orders ENCAP (36 B), completion status, READ (1,126 B), CLEAN (4 B), and verified cleanup status. The MCU checks marker and CRC before any publish, and its output is committed only after cleanup succeeds. Fault recovery invalidates the cached association and preserves the software fallback. The link is trusted; CRC detects accidental corruption. No production authenticated transport or deployment qualification is implied. [Protocol](fpga-resident-protocol.md) · [FIPS 202](https://csrc.nist.gov/pubs/fips/202/final)

![B5 encapsulation pipeline](../research/fpga/history/figures/b5.svg)

![Banked polynomial and compact Keccak datapaths](../research/fpga/history/figures/datapath.svg)

![Cold and warm transaction sequences](../research/fpga/history/figures/sequence.svg)

## Achievement, limits and next experiments

| Architecture | Packed COMB / FF / EBR / DSP | Routed fmax at 24 MHz constraint | Simulated encapsulation work |
|---|---|---:|---|
| Protocol 1 CS11 | 2,629 / 672 / 2 / 21 | 30.07 MHz | 21,909 cycles summed over isolated transforms |
| Protocol 2 | 3,555 / 792 / 6 / 21 | 28.09 MHz | 32,737 cycles per matrix job |
| Protocol 3 B5 | 10,035 / 3,208 / 8 / 21 | 26.41 MHz | 88,808 cycles per full warm job |

B5 changes the amount of algorithm covered, so its cycle count is larger despite much lower whole-operation communication. Independent API tests covered 80 ML-KEM-768 cases for pinned/cached and injected fallback paths. RTL checks covered two independent ACVP-derived encapsulation fixtures with exact ciphertext and secret, corruption, stale sequence, replacement, reset, abort and zeroization. Core BUSY is simulated, and fmax is routed internal timing. Neither proves probe-level SPI margin or wearable latency. B5 does not accelerate keygen or decaps. FPGA and wearable energy remain unmeasured for this comparison.

![Routed resources and timing](../research/fpga/history/figures/resources.svg)

![Supplied Experiment 7 phase counters and simulated cycle counts](../research/fpga/history/figures/phases.svg)

The original audit brief supplied individual phase counters for Experiment 7 trial 1. Preparation plus post-processing was 9.442 ms for encapsulation and 13.914 ms for decapsulation. RUN and RESET CRC timing may also appear under command and cleanup. Upload acknowledgements and buffer wipes are not uniformly included in the named counters. The figure therefore does not stack them or compare their sum with campaign medians.

At 24 MHz plus 4 MHz SPI the sequential floor is about **6.06 ms** (3.700 ms simulated core + 2.356 ms minimum wire). An illustrative 0.5 ms service allowance leaves 2.144 ms core at a 5 ms target and 1.144 ms at 4 ms. The matrix sequence alone is about 1.364 ms. First instrument Keccak, sampling, matrices, compression, wire and scrub as separate phases. Then test intermediate-width Keccak and memory scheduling before widening butterfly lanes. Higher fabric clock needs a freshly routed build. Faster SPI readout needs qualified sampling and CDC margins; 8 MHz is an analytical scenario, not a current release setting. DMA or DONE could reduce active MCU time if bounded ownership and wake behavior are verified. Canonical-key loading trades lower cold traffic for FPGA SHAKE128 expansion; use reuse count to decide whether it is worthwhile. Clock enables, MCU sleep, rail measurement, full wearable integration, key rotation and multi-device validation are separate research stages. [Complete optimization audit](fpga-b5-optimization-audit.md)

![Analytical target budgets and cold-load amortization](../research/fpga/history/figures/projection.svg)

## Missing evidence checklist

- Original T1–T6 physical transcripts if available and Experiment 1–7 raw boot logs, including Experiment 2 pass/fail by rate and the precise Experiment 4 variant for each boot.
- The full B0, B1-size, B1-speed, B2, B3, B4 and B5 boot captures, including original trial indices, both key generations, setup, warm samples, rejection where used and terminal pass/fail.
- Per-boot MCU, network-core and FPGA SHA-256, physical board and wiring/CS revision, requested and observed clocks, firmware profile, reset history and selection/aggregation rules for the headline values.
- Analyzer CS/SCLK/BUSY and optional DONE traces with correlated request identifiers, and any failed runs or link recovery captures.
- Matched rail traces, device-level application/transport latency and repeated trials across additional boards before claims about energy or deployment reliability.

The [evidence inventory](../research/fpga/evidence.md), release archive and [UART analysis tooling](../research/fpga/analyze_uart.py) describe how to add the missing data without editing the raw files. [Source datasets and plotting tools](../research/fpga/history/README.md)

## Source and artifact index

| Evidence | Reproducible lookup |
|---|---|
| First board top and bridge | `git show 32b209d:fpga/rtl/top/ntt_top.v` and `git show cbcb085:app/src/fpga_bridge.c`. The local `opt-baseline` ref includes the integration and later patch-path fixes. |
| Historical branches | Inspect `fpga-spi-bringup`, `fpga-optimization-wip` and `backup-burst-spi` with `git log --all -- fpga patches app/src/fpga_bridge.c`. `measurement`, `power-optimization` and `multi-device` track distinct research axes. |
| Original campaign materials | Local `build-fpga-bench-run/fpga-exp*.conf`, `capture_exp3.py`, experiment build/simulation logs, managed/manual CS diagnostics and `exp4-fpga-cs11-24mhz/nextpnr.log`. The committed artifact archive includes the historical B0 input trees and image pair. |
| Release behavior | `app/src/mlkem_cache_bench.c`, `app/src/fpga_bridge.c`, `fpga/rtl/control/matrix_sequence.v`, `fpga/rtl/core/keccak_sponge.v`, `fpga/rtl/core/warm_encap.v` and `fpga/rtl/interface/spi_poly.v`. |
| Offline verification | `fpga/tb/interface/tb_matrix_acvp.v`, `tb_full_acvp.v`, `fpga/tb/core/tb_keccak_sponge.v`, `fpga/scripts/test_bridge_math.py` and the archived route and verification logs inside [the release archive](../research/fpga/b0-b5-artifacts.zip). |
| Published engineering context | Wang et al. illustrate expression-level co-design over an integrated interconnect, while Xing and Li illustrate a compact integrated Kyber core. Their results establish architectural precedents; this project uses standardized ML-KEM and an external SPI boundary. [Wang et al.](https://doi.org/10.46586/tches.v2024.i3.99-135) · [Xing and Li](https://doi.org/10.46586/tches.v2021.i2.328-356) |
