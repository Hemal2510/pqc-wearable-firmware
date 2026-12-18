"""PPK2 discovery and source-meter capture (IRNAS ppk2-api 0.9.2)."""
import csv
import json
import math
import time

from data_recorder import FIELDS

SAMPLE_RATE = 100_000
FRAME_BYTES = 4
PPK2_USB_ID = (0x1915, 0xC00A)


def discover():
    from serial.tools.list_ports import comports
    return [port for port in comports() if (port.vid, port.pid) == PPK2_USB_ID]


def collect_bytes(device, output, duration_s, pre_roll_s):
    """Keep the USB reader free of per-sample parsing and CSV formatting."""
    started = time.monotonic()
    enable_at = started + pre_roll_s
    finish_at = enable_at + duration_s
    enabled_after_s = None
    frames_before_enable = None
    byte_count = 0
    while time.monotonic() < finish_at:
        chunk = device.get_data()
        if chunk:
            output.write(chunk)
            byte_count += len(chunk)
        if enabled_after_s is None and time.monotonic() >= enable_at:
            if byte_count < .9 * pre_roll_s * SAMPLE_RATE * FRAME_BYTES:
                raise RuntimeError("insufficient baseline samples; output still disabled")
            device.toggle_DUT_power("ON")
            enabled_after_s = time.monotonic() - started
            frames_before_enable = byte_count // FRAME_BYTES
        if not chunk:
            time.sleep(.001)
    return byte_count, enabled_after_s, frames_before_enable


def decode_bytes(device, raw_path, csv_path):
    index = 0
    with raw_path.open("rb") as raw, csv_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(FIELDS)
        while chunk := raw.read(64 * 1024):
            chunk = chunk[:len(chunk) - len(chunk) % FRAME_BYTES]
            if not chunk:
                break
            currents, digital = device.get_samples(chunk)
            if len(currents) != len(digital) or len(currents) * FRAME_BYTES != len(chunk):
                raise ValueError("decoder did not return one current and marker sample per frame")
            for current, marker in zip(currents, digital):
                writer.writerow((f"{index / SAMPLE_RATE:.5f}", current, marker))
                index += 1
    return index


def capture(device_port, millivolts, duration_s, pre_roll_s, out):
    from ppk2_api.ppk2_api import PPK2_API

    if not 1700 <= millivolts <= 3600:
        raise ValueError("voltage must be in the nRF5340 VDD range of 1700–3600 mV")
    if not all(math.isfinite(value) and value > 0 for value in (duration_s, pre_roll_s)):
        raise ValueError("duration and pre-roll must be positive and finite")

    class CheckedPPK2(PPK2_API):
        # The pinned implementation logs write errors without propagating them.
        def _write_serial(self, command):
            payload = self._pack_struct(command)
            if self.ser.write(payload) != len(payload):
                raise OSError("short PPK2 command write")

    device = CheckedPPK2(device_port, timeout=1, write_timeout=1)
    raw_path = out / "raw.ppk2"
    try:
        device.toggle_DUT_power("OFF")
        device.stop_measuring()
        device.ser.reset_input_buffer()
        device.get_modifiers()
        if not device.modifiers.get("Calibrated"):
            raise RuntimeError("PPK2 did not provide calibration metadata")
        (out / "calibration.json").write_text(json.dumps(device.modifiers, indent=2),
                                              encoding="utf-8")
        device.use_source_meter()
        device.set_source_voltage(millivolts)
        with raw_path.open("xb") as stream:
            device.start_measuring()
            byte_count, enable_s, frames_at_enable = collect_bytes(
                device, stream, duration_s, pre_roll_s
            )
    finally:
        try:
            device.toggle_DUT_power("OFF")
        finally:
            try:
                device.stop_measuring()
            finally:
                device.ser.close()

    sample_count = decode_bytes(device, raw_path, out / "raw.csv")
    nominal_count = (duration_s + pre_roll_s) * SAMPLE_RATE
    return {"sample_rate_hz": SAMPLE_RATE, "samples": sample_count, "raw_bytes": byte_count,
            "discarded_tail_bytes": byte_count % FRAME_BYTES,
            "host_enable_after_start_s": enable_s,
            "frames_read_before_enable": frames_at_enable,
            "timestamp_basis": "nominal sample index",
            "sample_count_fraction": sample_count / nominal_count,
            "complete": enable_s is not None and .98 <= sample_count / nominal_count <= 1.02}
