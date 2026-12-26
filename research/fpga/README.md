# OrangeCrab ML-KEM-768 benchmark reproduction

This project benchmarks ML-KEM-768 on an nRF5340 DK and an SPI-connected OrangeCrab. The application core runs wolfSSL and the benchmark, while the network core runs the HCI IPC image. The FPGA profiles progress from individual transforms to a single encapsulation request with a resident public key. This is a bench workload with a trusted board link. [Technical report](../../docs/fpga-benchmark-report.md) · [Protocol](../../docs/fpga-resident-protocol.md)

## Hardware and setup

Use an nRF5340 DK with its J-Link USB port, an OrangeCrab r0.2 LFE5U-25F-6 with its USB DFU port, short signal leads and a common ground. Check the board revisions and pin labels before attaching wires. The routed FPGA IO banks use 3.3 V LVCMOS. Verify that the DK GPIO supply and the actual signal levels are compatible with both boards before connecting, and use suitable level translation if needed. Power off both boards before changing wiring. Connect grounds and use the boards' documented power inputs. Leave the power rails between boards disconnected unless the hardware setup specifically calls for a shared supply.

~~~text
nRF5340 DK                     OrangeCrab r0.2
P1.15 SCK   -----------------> pad 0 / N17
P1.13 MOSI  -----------------> pad 5 / B10
P1.14 MISO  <----------------- pad 6 / B9
P1.12 CS_n  -----------------> pad 11 / A8  (CS11)
GND         ------------------ GND
logic analyzer optional <----- BUSY / B8
optional P0.29          <----- DONE / C8 (unused by these builds)
~~~

Install nRF Connect SDK v2.9.3, Nordic toolchain bundle b620d30767 (Zephyr SDK 0.17.0), Nordic nRF Command Line Tools with J-Link support, and OSS CAD Suite with Yosys, nextpnr-ecp5, ecppack, dfu-util and dfu-suffix. Use an nRF Connect SDK terminal or supply the SDK and toolchain paths to the build script. On Windows, OSS CAD Suite needs both its bin and lib directories on PATH. For host analysis install Python 3.12, pyserial and matplotlib. [Nordic SDK setup](https://nrfconnectdocs.nordicsemi.com/ncs/2.9.3/nrf/installation/install_ncs.html) · [OSS CAD Suite](https://github.com/YosysHQ/oss-cad-suite-build)

## Replay the preserved binaries

From the repository root in PowerShell, unpack the original artifacts and verify the archive's manifest.

~~~powershell
Expand-Archive research/fpga/b0-b5-artifacts.zip build/fpga-replay
$replay = (Resolve-Path build/fpga-replay).Path
foreach ($line in Get-Content "$replay/SHA256SUMS.txt") {
    $hash,$file = $line -split '  ',2
    if ((Get-FileHash -LiteralPath "$replay/$file").Hash -ne $hash) {
        throw "Hash mismatch $file"
    }
}
~~~

| Profile | MCU app | FPGA for independent replay |
|---|---|---|
| B0 | B0/merged.hex | B0/orangecrab.dfu, protocol 1 |
| B1-size | B1-size/merged.hex | No FPGA |
| B1-speed | B1-speed/merged.hex | No FPGA |
| B2 | B2/merged.hex | Same FPGA image as B0 |
| B3 | B3/merged.hex | B3/orangecrab.dfu, protocol 2 |
| B4 | B4/merged.hex | Same FPGA image as B3 |
| B5 | B5/merged.hex | B5/orangecrab.dfu, protocol 3 |

Set the profile name and choose the J-Link serial from nrfjprog's listing. For any independent FPGA replay, first put the OrangeCrab in DFU mode and run the DFU commands. During the ordered run B0 → B1-size → B1-speed → B2 → B3 → B4 → B5, program the FPGA at B0, B3 and B5. Leave the OrangeCrab running its user image before resetting the DK.

~~~powershell
$profile = 'B0'
nrfjprog --ids
$snr = Read-Host 'nRF5340 DK probe serial'
dfu-util -l
dfu-util -d '1209:5af0' -a 0 -D "$replay/$profile/orangecrab.dfu"
if ($LASTEXITCODE -ne 0) { throw 'FPGA download failed' }
~~~

All seven network-core HEX files are byte-identical. For a newly provisioned DK, program that image once. Skip this step on subsequent profiles if the matching network image is already installed. For B1-size and B1-speed skip the FPGA steps entirely.

~~~powershell
nrfjprog --program "$replay/$profile/merged_CPUNET.hex" --family NRF53 --snr $snr --coprocessor CP_NETWORK --sectorerase --verify
if ($LASTEXITCODE -ne 0) { throw 'Network flash or verify failed' }
~~~

For every profile, program the app core and open a UART capture at 115200 baud before resetting.

~~~powershell
nrfjprog --program "$replay/$profile/merged.hex" --family NRF53 --snr $snr --coprocessor CP_APPLICATION --sectorerase --verify
if ($LASTEXITCODE -ne 0) { throw 'App flash or verify failed' }
# Open the serial capture in a separate terminal before the next command.
nrfjprog --reset --family NRF53 --snr $snr
~~~

Choose the DK COM port from Device Manager. Capture continuously through the final PASS/FAIL line using your terminal's session logging or `python -m serial.tools.miniterm COM7 115200` with PowerShell `Tee-Object` in a separate terminal. Replace COM7 and save a unique file per boot such as `research/fpga/uart/B5/boot-01.log`. Record board revisions, wiring, clocks, firmware/FPGA hashes, tester date, reset order and configuration next to each capture. Preserve failed attempts as separate boots.

## Build from source

Use wolfSSL v5.9.1-stable. Check the pinned portable source blobs with `git hash-object`: wc_mlkem.c is `d03539f705398bf690656285ddcc448ee7ca1a67` and wc_mlkem_poly.c is `aa3d7835d5d104b3110c61821f3f4073cb38bbe3`. Zephyr stages the local source patches during configuration.

~~~powershell
git clone --depth 1 --branch v5.9.1-stable https://github.com/wolfSSL/wolfssl.git wolfssl
$sdk = Read-Host 'Path to nRF Connect SDK v2.9.3'
$toolchain = Read-Host 'Path to Nordic toolchain bundle b620d30767'
foreach ($profile in 'B1-size','B1-speed','B2','B3','B4','B5') {
    & fpga/scripts/build_benchmark_mcu.ps1 -Profile $profile -OutputRoot build/fpga-rebuild -WolfSsl wolfssl -Toolchain $toolchain -Zephyr "$sdk/zephyr"
    if ($LASTEXITCODE -ne 0) { throw "$profile build failed" }
}
py -3 fpga/scripts/build_ecp5.py --out build/fpga-rebuild/protocol2 --pipeline --fabric-mhz 24 --matrix --cs-site A8
py -3 fpga/scripts/build_ecp5.py --out build/fpga-rebuild/protocol3 --pipeline --fabric-mhz 24 --full-encap --skip-autoname --cs-site A8
~~~

Sysbuild emits merged.hex for the application and merged_CPUNET.hex for the network core. The build fragments live in app/fpga-b*.conf. To recreate a DFU file copy the desired ntt_top.bit to orangecrab.dfu and run $dfu-suffix -v 1209 -p 5af0 -a orangecrab.dfu$. Compare route closure, tool versions and output hashes. Exact archived replay is available even when a tool version or build path changes the emitted file.

B0 packages its archived MCU inputs under B0-source and its exact FPGA RTL under B0-fpga-source. Rebuild the MCU with the same SDK toolchain shell using `$env:WOLFSSL_DIR = (Resolve-Path wolfssl).Path` and `west build --sysbuild -b nrf5340dk/nrf5340/cpuapp -d build/fpga-rebuild/B0 build/fpga-replay/B0-source/app -- "-Dapp_EXTRA_CONF_FILE=$replay/B0/fpga-exp7-4mhz-async.conf"`. The archived B0 MCU uses driver-managed chip select and a 25 µs forced gap, which differs from the checkpoint's manual CS path.

From the extracted B0-fpga-source directory, run `yosys -s synth.ys`, `nextpnr-ecp5 --25k --package CSFBGA285 --speed 6 --json ntt_top.json --lpf ntt_top.lpf --freq 24 --router router2 --seed 1 --report timing.json --textcfg ntt_top.config`, and `ecppack --compress --freq 38.8 --input ntt_top.config --bit ntt_top.bit`. Use the preserved DFU for exact replay.

## Acceptance and troubleshooting

- B0/B2 should report a requested 4 MHz rate, byte-exact software comparison, three FPGA keygen forward operations, valid and implicit-rejection handling and zero unexpected fallbacks. Confirm physical SCLK and CS with an analyzer before treating the requested rate as measured.
- B1–B5 should end in PASS ML-KEM-768 public-data benchmark. Record both keys and all 15 candidate/control pairs per key. B3–B5 require one successful FPGA job and zero bridge errors per candidate, plus byte-exact ciphertext and shared-secret comparison. Keyword PASS alone does not supply a latency sample.
- If DFU exits silently on Windows, add the OSS CAD Suite bin and lib directories to PATH and retry dfu-util --version. If no OrangeCrab appears, check bootloader mode and a data-capable USB cable. If west is missing, open the SDK terminal or use that SDK's Python with -m west. If INFO fails, check the protocol pairing, that CS is on pad 11 rather than pad 1, common ground, reset and the 250 kHz boot probe. Preserve logs from CRC errors, timeouts and unexpected fallbacks.
- Run `py -3 research/fpga/analyze_uart.py research/fpga/uart build/fpga-analysis` for raw summaries. It exports joined per-sample counters, group statistics and a plot when captures are present. Keep first-after-load samples separate from steady-state and compare MCU candidate versus FPGA candidate with the same API boundary. [Evidence inventory](evidence.md)
- Run `py -3 research/fpga/plot_reported.py` to regenerate the figure of the two reported estimates.
