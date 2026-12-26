# OrangeCrab ML-KEM-768 benchmark and experimental report

## Result and evidence

The experimenter reported successful physical testing of B0, B1-size, B1-speed, B2, B3, B4 and B5. Reported warm B5 encapsulation was approximately **7.283 ms**, against **7.53 ms** for the optimized MCU. The difference is **0.247 ms**, about **3.3%**. The aggregation statistic, exact MCU profile, trial selection and distribution have not been independently verified. Because the margin is small, collect paired boots and timing tails before drawing a reproducibility conclusion. [Physical evidence inventory](../research/fpga/evidence.md)

![Two experimenter-reported warm encapsulation estimates](../research/fpga/reported-warm-encapsulation.png)

| Profile | Physical result currently available | Minimum protocol wire bytes / frames, encapsulation |
|---|---|---:|
| B0 | PASS reported. Historical Experiment 7 median is 45.34 ms. The replay median is pending. | Historical firmware count 7,511 / 56 |
| B1-size | PASS reported. Profile-specific timing pending. | 0 / 0 |
| B1-speed | PASS reported. Profile-specific timing pending. | 0 / 0 |
| B2 | PASS reported. Timing pending. | 7,469 / 49 |
| B3 | PASS reported. Timing pending. | 7,539 / 38 |
| B4 | PASS reported. Cold and warm timings pending. | 7,539 / 38 cold, 2,775 / 14 warm |
| B5 | PASS reported. Warm approximately 7.283 ms. Cold timing pending. | 1,178 / 5 warm, plus 4,806 / 26 for empty-cache provisioning |

Counts for B2–B5 are analytical minima. Each extra STATUS clocks six bytes and adds a frame, while replacement can also add RESET plus status. Cold B5 public operands and hash total 4,640 payload bytes. Their wire floor including minimum framing is 9.612 ms at 4 MHz, plus host validation, public expansion and any replacement overhead. No physical cold latency, variance, percentile, phase split, bytes, frames or poll distribution can be inferred from the two reported headline values. For each available boot, the analyzer exports samples and count, min, max, mean, median and sample standard deviation by comparable group. [Analyzer](../research/fpga/analyze_uart.py)

## Architectural progression

~~~text
B0/B2  MCU matrix + sampling + products + encoding
         <-> SPI uploads and downloads for each NTT or inverse
B3/B4  MCU hash + sampling + final encoding
         <-> packed y and four inverse results
         FPGA runs NTT -> multiply/MAC -> inverse; B4 retains A^T and t
B5     MCU verifies key and provisions A^T, t and H(ek) at cold setup
         -> fresh m -> FPGA G, SHAKE256/CBD, matrix engine, compression
         <- c || K <- validated response, followed by cleanup
~~~

The original v4 250 kHz implementation issued one transaction per coefficient and historical keygen/encap/decap medians were about 293/678/1,062 ms. B0 is the later Experiment 7 baseline with burst SPI, isolated NTT/INTT for encapsulation and a fused polynomial dot product for part of decapsulation. At 4 MHz the historical 7,511 encapsulation bytes alone consume 15.022 ms before gaps. Six forward transforms exist mathematically in keygen, three of which go to the FPGA. The other three are fused into MCU error-polynomial addition.

B1 retains the canonical decoded key, H(ek) and the transposed public matrix. Encapsulation reads that matrix directly. This removes per-call import, public hashing and SHAKE128 matrix expansion in the warm state. Size and speed variants use the same algorithm and allocation boundaries with different compiler optimization settings. B2 retains the arithmetic partition and improves CRC, coefficient normalization, buffer staging and timeout/recovery behavior. It also changes SPI completion and CS handling, so any B0/B2 gain cannot be attributed to CRC alone.

The rank-3 K-PKE encrypt operation works modulo q=3329 with 256 coefficients per polynomial. B3 and B4 perform three forward transforms, 12 base-case polynomial products with accumulation across four dot products, and four inverse transforms. B3 reloads the public operands on every candidate call. B4 caches the nine transposed-matrix polynomials and three public-key polynomials. The protocol packs two coefficients into three bytes and checks sequence, CRC, canonical values and domains. B5 retains those operands plus H(ek), computes SHA3-512 G and seven SHAKE256/CBD samples, then compresses and packs the ciphertext. The MCU generates fresh randomness and handles authentication policy. It checks the response and publishes only after job-local secret cleanup succeeds. [Algorithm standard](https://csrc.nist.gov/pubs/fips/203/final) · [Wire protocol](fpga-resident-protocol.md)

## Verification and resource evidence

| FPGA image | Packed combinational cells | FF | EBR | DSP | Routed fabric fmax | Simulated encapsulation BUSY |
|---|---:|---:|---:|---:|---:|---:|
| B0/B2 protocol 1 | 2,629 | 672 | 2 | 21 | 30.07 MHz | 0.913 ms across isolated calls |
| B3/B4 protocol 2 | 3,555 | 792 | 6 | 21 | 28.09 MHz | 32,737 cycles, 1.364 ms |
| B5 protocol 3 | 10,035 | 3,208 | 8 | 21 | 26.41 MHz | 88,808 cycles, 3.700 ms |

All FPGA figures use the 24 MHz fabric constraint. The routed frequencies characterize internal paths. They do not establish an allowable SPI rate. Offline evidence includes the existing regression suite, an exhaustive Barrett model and CRC state-byte check, two independent ACVP-derived matrix and full-encapsulation fixtures, and 80 NIST ML-KEM-768 API cases each for the pinned library, cached path and two failure-injection configurations. Simulated tests exercised corrupt frames, stale replies, key replacement, reset, abort, cleanup and fallback. These checks and the reported hardware PASS are distinct evidence.

## Comparison method and limits

Use matched API timings for candidate and control with the same fresh logical randomness. Benchmark B1-size and B1-speed separately. Report RNG and cold preparation separately, include the effective link frequency, and identify first-after-key-change and steady-state samples. B0/B2 use a deterministic legacy API benchmark and their setup is outside the timed operation. B1–B5 time the KEM call separately from RNG, with cold MCU import/matrix preparation logged separately. For B4/B5, first candidate operations include device provisioning since it occurs inside the bridge. Report warmed key cache and cold provisioning independently. UART print time is outside the bench timing window. SPI and wait counters can overlap and should not be blindly summed.

B5 only accelerates encapsulation. It depends on public-key reuse to amortize setup. There are no supported B5 keygen or decapsulation speedups or wearable energy results. Packet signaling, radio behavior, authenticated provisioning and energy require separate integration measurements. [Detailed implementation](fpga-resident-implementation.md)
