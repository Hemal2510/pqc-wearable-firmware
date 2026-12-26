# Wearable PQC Firmware

Firmware development repository for an ultra-low-power wearable post-quantum cryptography (PQC) platform based on the Nordic nRF5340 and future FPGA acceleration support.

---

## Project Goals

- Develop a modular embedded firmware architecture using Zephyr RTOS
- Learn and implement low-power embedded system workflows
- Prepare communication interfaces for FPGA integration
- Benchmark cryptographic and communication workloads
- Build a scalable firmware foundation for wearable PQC systems
- Explore secure communication using post-quantum cryptography

---

## Current Status

- Nordic nRF Connect SDK (NCS v2.9.3) environment configured
- Zephyr RTOS build workflow validated
- nRF5340 target successfully compiling
- Modular firmware project structure initialized
- Basic RTOS-oriented application architecture established

---

## Repository Structure

app/
├── include/
├── src/
├── boards/
├── CMakeLists.txt
└── prj.conf

---

## Current Development Focus

- Zephyr RTOS fundamentals
- Embedded C development
- Build system understanding
- Modular firmware organization
- Task/thread architecture
- Logging and debugging workflows

---

## Planned Learning & Development Areas

### Core Embedded Systems

- GPIO
- UART
- SPI
- I2C
- Timers
- Interrupts
- DMA
- Power management

### RTOS & Firmware

- Zephyr RTOS
- Multithreading
- Synchronization primitives
- Scheduling
- Driver architecture
- Device Tree fundamentals

### Communication & Security

- BLE communication
- Secure DTLS communication
- PQC integration
- ML-KEM
- Dilithium
- Cryptographic benchmarking

### Hardware Integration

- FPGA communication interfaces
- Sensor interfacing
- Hardware acceleration workflows
- SPI bridge architecture

---

## Build Environment

- Nordic nRF Connect SDK: v2.9.3
- Zephyr RTOS: v3.7.99-ncs2
- Target Board: nRF5340DK
- Toolchain: Zephyr SDK 0.17.0

---

## Build Command

```bash
west build -b nrf5340dk/nrf5340/cpuapp
# FPGA benchmark reproduction

For the OrangeCrab and nRF5340 B0–B5 release, start with the [hardware, build and flash guide](research/fpga/README.md). See the [experimental report](docs/fpga-benchmark-report.md) and [B5 optimization audit](docs/fpga-b5-optimization-audit.md).
