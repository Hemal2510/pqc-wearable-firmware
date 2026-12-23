# OrangeCrab and nRF5340 DK bench procedure

Start with the final **12 MHz FPGA image and polling MCU image at 250 kHz**. Keep the historical v4 firmware and bitstream together for the comparison run. New firmware probes for protocol version 1 and rejects a v4 or legacy-v5 image.

## Build and identify the images

Use the pinned NCS and wolfSSL dependencies in [the build instructions](fpga-development.md). The FPGA programs produce raw bitstreams, SHA-256 files, cell counts and nextpnr timing reports.

```powershell
py -3 fpga/scripts/test_rtl.py --exhaustive-barrett
py -3 fpga/scripts/test_rtl.py --pipeline --fabric-mhz 24 tb_ntt_top_spi tb_spi_poly tb_resident_poly
py -3 fpga/scripts/build_ecp5.py --out build-fpga-12
py -3 fpga/scripts/build_ecp5.py --pipeline --fabric-mhz 24 --out build-fpga-24
```

Run MCU commands from the project root in the pinned Nordic toolchain environment. Set `ZEPHYR_BASE` and `WOLFSSL_DIR` to the installed source trees. Use an independent build directory for each profile.

```powershell
$root = (Get-Location).Path.Replace('\', '/')
cmake -S "$env:ZEPHYR_BASE/share/sysbuild" -B build-mcu-poll -G Ninja "-DBOARD=nrf5340dk/nrf5340/cpuapp" "-DAPP_DIR=$root/app"
cmake --build build-mcu-poll

cmake -S "$env:ZEPHYR_BASE/share/sysbuild" -B build-mcu-fused-async -G Ninja "-DBOARD=nrf5340dk/nrf5340/cpuapp" "-DAPP_DIR=$root/app" "-Dapp_EXTRA_CONF_FILE=$root/app/fpga-fused.conf;$root/app/fpga-async.conf"
cmake --build build-mcu-fused-async
```

`app/fpga-rate-sweep.conf` enables the diagnostic SPI frequency sweep. The sweep tests supported rates and restores 250 kHz. To benchmark the KEM at a physically qualified rate, build with a local config fragment containing `CONFIG_WEARABLE_FPGA_SPI_KHZ=1000` or the selected value. The MCU always probes at 250 kHz first. For the normal wearable path, use `app/fpga-wearable.conf` and optionally `app/fpga-fused.conf`. Use the polling profile first, then enable the interrupt and async options individually if diagnosing issues.

## Wiring

Verify that the board is an OrangeCrab LFE5U-25F compatible with the -6 routing target. Power the boards using their normal supply inputs, confirm a compatible logic-level reference and connect grounds. Review the PCB silkscreen against the named GPIO pads before attaching wiring.

| Signal | nRF5340 DK | OrangeCrab pad | ECP5 site |
|---|---|---|---|
| SCK | P1.15 | 0 | N17 |
| MOSI | P1.13 | 5 | B10 |
| MISO | P1.14 | 6 | B9 |
| CS active low | P1.12 | 1 | M18 |
| DONE optional | P0.29 | 9 | C8 |
| BUSY trace optional | Logic analyzer input | 10 | B8 |
| Ground | GND | GND | — |

The board RSTn remains on V17. On the new FPGA image it resets the fabric protocol and scrubs the coefficient storage before further commands. An external MCU reset wire is unnecessary. BUSY and DONE describe different boundaries. BUSY marks actual core execution, and DONE indicates a completed valid computation. SPI MISO floats while raw CS is inactive.

## Run and record

1. With the hardware and programmer identified, use the OrangeCrab bootloader DFU workflow for the matching raw bitstream. For the usual project USB DFU bootloader, copy the raw `.bit` to `.dfu`, add the suffix with `dfu-suffix -v 1209 -p 5af0 -a ntt_top.dfu`, confirm the board with `dfu-util -l`, then use `dfu-util -d 1209:5af0 -a 0 -D ntt_top.dfu`. Restart normally, and program both nRF5340 sysbuild image domains through the SDK runner, for example `west flash -d build-mcu-poll` when the runner and SDK workspace are configured.
2. Record firmware commit, both MCU image hashes, raw FPGA image hash, board revisions, wiring, voltage and tool versions. Capture serial and a logic-analyzer trace at 250 kHz. Verify CS setup/hold, actual SCLK, MSB setup, MISO output timing, BUSY/DONE ordering and zero unexpected fallback. Confirm that repeating the test after power-on reset gives the same result.
3. Require all three deterministic KEM cases to pass. Isolated mode expects 18 forward hooks and 14 inverse hooks per trial, with no resident entry. The fused profile expects 12 forward hooks, 12 inverse hooks and two resident entries. Each trial includes ordinary and implicit-rejection decapsulation. Check full API wall times and per-phase counters. An independent known-answer corpus and real wearable checks are additional acceptance runs.
4. Run the rate sweep on the 12 MHz image for 250, 500, 1000 and 2000 kHz. Start the 24 MHz image again at 250 kHz and repeat the lower rates before trying 4000 kHz. The logs report a requested rate. Use the analyzer to verify the physical rate and margin. Repeat varied vectors, board resets and long runs at every rate considered for use. Treat any mismatch, malformed response, timeout or unexpected fallback as a failed configuration.
5. Compare polling with DONE on P0.29 and async SPIM. To check recovery, exercise a planned truncated load or reset using the diagnostic setup and confirm that subsequent clean requests work, or that firmware uses software after a failed recovery. Confirm that a fresh request receives a fresh DONE with the expected sequence. Measure BUSY width and the time from the final RUN edge or CS release to BUSY, and from DONE through final readback.
6. Compare the historical v4, isolated guarded and resident profiles at common SCLK before comparing their best qualified rates. Preserve API timings, raw traces, transferred bytes, frames, errors, recoveries and execution counts. Then run the wearable configuration through boot, reconnect and authenticated reporting with the actual BLE peer. Archive failures as well as successful runs.

The offline results qualify these images to enter bench testing. They establish no measured device latency, SPI error rate, wearable performance or energy benefit.
