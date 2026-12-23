# FPGA development baseline

The baseline targets the OrangeCrab LFE5U-25F-6 CSFBGA285 and the nRF5340 DK application core with the network-core HCI IPC image. The original v4 and v5 Git objects retain the historical bring-up builds.

## Offline regression and bitstream

With Python 3.12 and Icarus Verilog 12 on PATH, run `py -3 fpga/scripts/test_rtl.py` from the repository root. Generated vectors and simulations live in `build-rtl`. The top-level test drives mode-0 SPI and compares forward output against the checked-in FIPS 203 vector, then checks the inverse of the resident polynomial. It runs through both legacy and burst framing.

With OSS CAD Suite 20260707 on PATH, run `py -3 fpga/scripts/build_ecp5.py`. This selects the 25F, package CSFBGA285, speed grade 6, 48 MHz oscillator, 12 MHz default fabric constraint and seed 1. The build archives tool versions, synthesis and routing logs, timing JSON, the raw bitstream and SHA-256 under `build-fpga`. The `--synth-only` option stops after netlist generation. The script never programs a device.

## MCU firmware

Use nRF Connect SDK v2.9.3 (nrf `6961c01f95c2ec9f0f61870b68904bd398811f49`, Zephyr `aa34a5632971262ce4002e73ed0fb09e9bd14808`) with Nordic toolchain bundle `b620d30767` and Zephyr SDK 0.17.0. Install the SDK using its release manifest so its other modules are selected together. Obtain pristine wolfSSL `v5.9.1-stable`. The expected original Git blob for `wolfcrypt/src/wc_mlkem_poly.c` is `aa3d7835d5d104b3110c61821f3f4073cb38bbe3`. CMake copies that file under the build and applies the checked-in integration patch there.

From the SDK toolchain environment, set `ZEPHYR_BASE` to that SDK's Zephyr directory and use the following from the repository root. Calling CMake directly also works when the Nordic SDK and application reside on different Windows drives.

```powershell
$env:WOLFSSL_DIR = 'D:/path/to/wolfssl'
cmake -S "$env:ZEPHYR_BASE/share/sysbuild" -B build-mcu-v5 -G Ninja "-DBOARD=nrf5340dk/nrf5340/cpuapp" "-DAPP_DIR=$((Get-Location).Path)/app"
cmake --build build-mcu-v5
```

Review the recovered clock sweep as a diagnostic. Its requested SPI rate is not a measured rate. The bench expects SCK P1.15, MOSI P1.13, MISO P1.14, CS P1.12 and a shared ground. The historical hardware comparison used 250 kHz.

See [the development report](fpga-development-report.md) and [physical test procedure](fpga-physical-testing.md) for the final profiles, artifact comparisons and firmware build variants.
