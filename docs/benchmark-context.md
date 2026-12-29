# Literature and benchmark context

| Evidence | Platform and workload | Metric and interpretation |
|---|---|---|
| [MCU bench results](https://github.com/Hemal2510/pqc-wearable-firmware/blob/power-optimization/research/mcu/README.md) | nRF5340 DK, ML-KEM-768 and ML-DSA-65, isolated operations at the P22 rail | Physical PPK2 energy at a recorded 3.000 V; warm operation latency and linked memory are also reported. |
| [FPGA B0–B5 report](https://github.com/Hemal2510/pqc-wearable-firmware/blob/fpga-optimization/docs/fpga-benchmark-report.md) | nRF5340 plus OrangeCrab ECP5, isolated ML-KEM-768 | Historical physical latency and resource results. Keep modeled energy and projected break-even separate from measured energy. |
| [Wang et al., TCHES 2024(3), pp. 99–135](https://d-nb.info/1336785667/34) | RISC-V SoC FPGA co-design for pre-standard Kyber and Dilithium | Integrated accelerator performance and code size. The SoC interconnect differs from the SPI boundary here. |
| [Xing and Li, TCHES 2021(2), pp. 328–356](https://d-nb.info/1228598444/34) | Standalone FPGA candidate Kyber at module ranks 2, 3 and 4 | Hardware cycle counts and resources. The k=3 results describe the candidate parameter set and hardware execution boundary. |
| Wearable and protocol-level benchmarks | Sensor, MCU, radio, gateway and any attached accelerator | Report energy or average power requires a separate end-to-end experiment with cadence, rail boundary and acceptance rate reported. |
| ASIC comparisons | Technology node, voltage, clock and workload must be specified | Keep measured silicon separate from simulation, synthesis and power estimates. No normalized ASIC energy figure is established here. |

The project's contribution is implementation, optimization, physical energy characterization and investigation of architectural trade-offs. Benchmark comparisons should identify the operation, parameter set, setup inclusion, clock, voltage, sample count and whether results are measured or modeled. Reedited tables should cite original sources and mark any unverified figures. [NIST FIPS 203](https://csrc.nist.gov/pubs/fips/203/final) · [NIST FIPS 204](https://csrc.nist.gov/pubs/fips/204/final)
