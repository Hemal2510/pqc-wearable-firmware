# nRF5340 DK measurement foundation

The measurement branch starts at main commit
`6670f8e3a867c9b92e49e02a6b4b0fd625ffdbf3`. Build validation uses nRF Connect SDK
2.9.3 and a clean wolfSSL checkout at
`dd6da70d395a0cb26446326f329678fe3bfb212c`. Record the actual firmware
commit, wolfSSL revision, any source changes, and configuration for each run.

## Baseline audit

The MAX30102 is polled every 20 ms over I2C. Valid readings can enter the
reporting queue at most once every two seconds. The crypto task uses software
wolfSSL ML-KEM-768, HKDF-SHA256 and ChaCha20-Poly1305, then signs with ML-DSA-65.
The BLE task handles key provisioning and sends a fragmented report. The server
reassembles notifications and validates replay counters, signatures and AEAD.
Device keys and sequence state use NVS. The baseline starts an SPI/FPGA bring-up
path, but packet cryptography calls software wolfSSL. The existing NTT manager
is an FPGA interface. The software transform lives inside wolfSSL. Packet
timestamps use MCU uptime in milliseconds.

GPIO windows measure independently on the PPK2 sample clock. The full
experiment design needs separate operation outcomes, sequence numbers and
server timestamps. BLE host submission, controller completion and server
validation need distinct events. To compute one-way latency, establish a
shared time reference and record its uncertainty. Energy in overlapping gates
includes concurrent work and must not be summed across gates.

## Firmware and marker windows

Open an NCS 2.9.3 terminal on Windows. Use an SDK and repository on the same
drive, or set ZEPHYR_BASE to the SDK's Zephyr directory and invoke west from
the repository. Place a clean wolfSSL checkout at the worktree's wolfssl
directory. From the worktree root run:

```powershell
west build --sysbuild -b nrf5340dk/nrf5340/cpuapp app -d build-normal
west build --sysbuild -b nrf5340dk/nrf5340/cpuapp app -d build-measurement -- '-Dapp_EXTRA_CONF_FILE=measurement.conf'
west flash -d build-measurement
```

Flash only after selecting the target DK. Preserve its NVS partition and
avoid adding an erase or recover option to the flash command.

| PPK2 input | nRF5340 DK pin | Rising edge | Falling edge |
|---|---|---|---|
| D0 | Arduino A0, P0.04 | Marker GPIO initialization complete in main | Application initialization complete, before tasks start |
| D1 | Arduino A1, P0.05 | Before sensor read | Sensor read returns |
| D2 | Arduino A2, P0.06 | Before report encryption | Signing returns or encryption fails |
| D3 | Arduino A3, P0.07 | Before fragmented report submission | Submission returns, including error returns |
| D4 | Arduino D2, P1.04 | Host requests advertising (including restart) | Connection succeeds or advertising start fails |
| D5 | Arduino D3, P1.05 | Successful connection callback | Disconnection callback |

The interval from D5 falling to its next rising edge measures reconnection
from the firmware callback perspective. D4 represents the advertising
phase, with radio events occurring inside the gate. D5 includes all
connected activity. To measure connected idle, select a quiet time range
with no sensor report traffic and document the selection.

The pin selection was checked against the NCS 2.9.3 board DTS and application
GPIO declarations. Reserve A0–A3 on the physical setup and verify the generated
devicetree and installed shields before connection. D0 excludes reset and
Zephyr initialization before main. D3 includes queuing and backpressure.
The marker edges alone carry no result status. Run the existing server with --measurement-events <path> to preserve packet reassembly and decision timestamps, signature status and sequence numbers in JSONL. The server requires FIPS 204 verification in this mode. Archive the JSONL alongside the trace. MCU uptime and server monotonic timestamps have separate origins. The measurement configuration
disables Zephyr logging, printk, the UART console, and the legacy FPGA SPI interface.

For power wiring, use the revision-specific Nordic current-measurement guide.
P22 is the VDD measurement break and P23 is VDDH. Check SB40/SB41 and the power
routing on the actual board before modifying either bridge. Confirm the PPK2
logic reference and common ground using the PPK2 user guide. Check which rail
powers the external sensor and record whether its current crosses the measured
break. Physical wiring has not been verified. Keep PPK2 output off until the
wiring is confirmed. For a future cold-boot capture, establish a pre-trigger
baseline before MCU power is applied.

- [Nordic nRF5340 DK current measurement](https://docs.nordicsemi.com/r/bundle/ug_nrf5340_dk/page/ug/dk/hw_measure_current.html)
- [Nordic Power Profiler Kit II](https://www.nordicsemi.com/Products/Development-hardware/Power-Profiler-Kit-2/)

## Windows Python capture and analysis

```powershell
cd measurement
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m unittest discover -s tests -v
.\.venv\Scripts\python.exe measure.py check
```

Use `measure.py check --ppk2` to enumerate matching USB ports without opening
a connection. For an authorized source-meter run, first verify the wiring,
measured rail, board revision, and absence of any other source on that rail.
Select the instrument's control port and pass the voltage appropriate to the
whole circuit. The following illustrates the CLI for a future approved run:

```powershell
.\.venv\Scripts\python.exe measure.py capture --port COM7 --millivolts 3000 --duration 20 --pre-roll 2 --firmware-commit (git rev-parse HEAD) --hardware "nRF5340 DK + PPK2" --conditions "record rail, revision, and sensor supply" --confirm-wiring
```

The capture writes original instrument bytes, calibration metadata, a
normalized CSV, and capture diagnostics. The source is enabled only after
baseline bytes have been recorded. The enable timestamp is on the host
clock. The sample count before the enable command is only an estimate of its
position in the waveform because USB buffers can delay delivery. Sample-index
timestamps and the observed sample count cannot prove every frame arrived.
Compare captures against a known load and the official Nordic application
before collecting research data. A failed or interrupted acquisition can
leave a partial recording. Treat an output-disable error as requiring a
physical check of the source.

- [IRNAS ppk2-api 0.9.2 source](https://github.com/IRNAS/ppk2-api-python/tree/v0.9.2)
- [Nordic PPK2 Windows USB identification](https://devzone.nordicsemi.com/f/nordic-q-a/114776/how-to-determine-the-ppk2-serial-number/502765)

The default CSV schema is time_s,current_ua,digital, with a packed digital
byte expressed in decimal or 0x-prefixed hexadecimal. Supply the actual
Nordic export column names and units through report options. If the export
has individual logic columns, normalize the desired channel to 0/1 and use
bit 0. Keep the original export alongside the normalized input. For example,
after substituting values for the measured rail and capture settings:

```powershell
.\.venv\Scripts\python.exe measure.py report capture.csv --voltage 3.0 --sample-rate 100000 --firmware-commit (git rev-parse HEAD) --hardware "nRF5340 DK + PPK2" --conditions "sensor acquisition; record rail and setup details" --digital-bit 1
```

Omit the bit to integrate the entire capture. Each run writes raw.csv,
metadata.json and analysis.json to a unique UTC results directory, plus PNG
and SVG plots for valid windows. Clipped gates and in-window sample gaps
produce failed windows and a nonzero exit status. Set --expected-windows to detect missing complete windows, and --server-events to archive and summarize the server JSONL with the capture.
The acceptance fraction describes reassembled packets that reached the server.
It excludes packets lost before reassembly. Server validation timing stays
on the host's monotonic clock. Integration holds each measured current until the next sample timestamp. Energy is charge times the recorded rail voltage, so record actual rail voltage and use a stable supply. A source with synthesized
timestamps can conceal transport loss. Preserve the original raw files and
a checksum manifest in research storage outside Git.

## Physical acceptance

1. Confirm DK revision, rail, sensor power path, grounds and signal levels.
2. Verify zero-current and known-load captures, then confirm logic polarity
   and each gate on the board.
3. Capture with a pre-roll and post-roll. Compare energy to an independently
   exported Nordic capture at the same rail voltage and export resolution.
4. Confirm enrollment, authenticated reporting and persistent replay state
   on both firmware builds. Confirm the reporting cadence with valid input.
5. Confirm capture completeness and document setup and flashing commands
   alongside the archived raw traces.

Isolated crypto benchmarks, full lifecycle sequences, and synchronized
device-to-server correlation are still pending. Synthetic samples and mock
instrument tests verify software behavior. Source-meter operation and marker
levels still require physical acceptance.

