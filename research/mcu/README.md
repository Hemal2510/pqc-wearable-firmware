# Preliminary MCU energy characterization

The nRF5340 DK ran 27 isolated application-core configurations using synthetic inputs. The [exact experiment directory and command sheet](experiment-commands.md) lists each ID, firmware profile, operation selector, iteration count and capture duration. The [bench runbook](../../measurement/MCU_BENCH_RUNBOOK.md) covers setup, wiring transitions, independent repeats and analysis.

## Results

| Operation | Reference mean gross energy | Resident mean gross energy | Reduction |
|---|---:|---:|---:|
| ML-KEM-768 encapsulation, E03 → R02 | 173.93 µJ | 93.64 µJ | 46.16% |
| ML-DSA-65 signing, E07 → R03 | 1,674.07 µJ | 1,178.73 µJ | 29.59% |
| Isolated report cryptography, E17 → R04 | 1,768.82 µJ | 1,179.52 µJ | 33.32% |

These are warm-operation means within the matched primary r01 captures. The aggregation excludes the first observed operation after fixture setup and calculates reductions before rounding. The reference is this project's controlled implementation before residency. Both PQC parameter sets retain NIST security category 3. The report workload includes the report KDF, AEAD and signature path and excludes NVS, sensing, BLE and server activity. Whole-wearable power below 5 mW remains unverified. Independent repeat measurements are pending.

- [All capture summaries in CSV](results.csv) and [JSON](results.json)
- [All resolved energy distributions](energy.png) and [latency distributions](latency.png), showing within-capture median and P95
- [Resident energy, latency and linked memory](resident.png)
- [Clock, compiler, Thumb-2 and LTO comparisons](mcu-variants.png)
- [Generated reference comparisons](headline-comparisons.md)

Linked flash and RAM are extracted from the archived map. Stack high-water requires a separate diagnostic image. Compare O05 with O04 to control for local ISR tables. O02 records the configured 128 MHz clock. Interpret it as a measured frequency comparison only after separately qualifying the actual clock.

## Measurement provenance and limitations

The consolidated results report **3.000 V** at the P22 DUT-side VDD_nRF boundary with SW6 in nRF ONLY. This is the analysis voltage recorded in the manifests. The rail may include powered support circuitry. The PPK2 native sample rate is 100 kSa/s. Within-run operation counts cannot substitute for independent captures.

E00/r01 aborted before producing a capture summary. E00/r02 observed 2 of 30 empty-gate pulses, both too short for resolved energy. E01/r05 missed all expected markers and E01/r07 is the resolved retry. E08/r01 also missed all markers. E08/r02 is the resolved retry. Keep all rows and the original raw traces. Review the errors and resolution flags before drawing conclusions or calculating reductions.

All 29 summaries identify firmware commit `2d280e9e51c3efe08383a8eaaa54e91ecaaa4fb0` and wolfSSL source SHA-256 `0dcca57772ca992a3bb72e5cb89df7fcc43e21243f588e04be036a69fa799ce2`. The captured source manifest recorded a fingerprint without a Git revision. All 595 archived source-file hashes match a clean checkout of wolfSSL `dd6da70d395a0cb26446326f329678fe3bfb212c`, the revision requested by the west manifest. They also match the local `wolfssl/` and preserved `build-baseline-source/wolfssl/` copies. Keep line-ending conversion disabled during checkout and compare with the [per-file hashes](wolfssl-files.json). The archived [build manifests](build-manifests.json) identify each profile, fragment and artifact hash.

## Evidence and regeneration

The original session remains at `build/mcu-bench-session`. The [inventory](evidence-inventory.csv) gives session-relative paths and byte counts, with SHA-256 for lightweight evidence and build artifacts. Raw capture hashes are omitted. Follow `<ID>/<run>/<UTC>/raw.ppk2` or `raw.csv` for native traces, `<UTC>/calibration.json` and `capture.json` for capture metadata, `<ID>/<run>/manifest.json` and `acceptance.json` for run identity and validity, `analysis/` for gate statistics and `build/` for firmware evidence. Prebuilt standalone images and a programming sheet remain under `build/mcu-prebuild-20261228-182529`.

Preserve the full session and matching wolfSSL tree in a versioned institutional archive with restricted access, checksums and a verified second copy. The public summaries use synthetic bench workloads. Review identity, local paths and any physiological data before sharing additional files.

```powershell
py -3.12 -m pip install -r measurement/requirements.txt
py -3.12 measurement/mcu_bench_session.py aggregate
py -3.12 research/mcu/plot_comparisons.py
```

The aggregate command reaggregates the local session. The last command regenerates the comparison plots and table from the published JSON. Preserve the published snapshot when comparing a new session.
