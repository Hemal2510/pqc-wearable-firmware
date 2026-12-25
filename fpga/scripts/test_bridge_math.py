"""Compile and exhaustively check the firmware's CRC byte update and reductions."""
import argparse
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--cc", default="gcc")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    bridge = (ROOT / "app/src/fpga_bridge.c").read_text()
    crc = re.search(r"static uint16_t crc16\(.*?\n}", bridge, re.S).group()
    crc = crc.replace("crc16(const", "crc16(uint16_t crc, const")
    crc = crc.replace("    uint16_t crc = 0xffff;\n", "")
    reducer = re.search(r"static uint16_t reduce_residue\(.*?\n}", bridge, re.S).group()
    harness = out / "bridge_math.c"
    harness.write_text("#include <stdint.h>\n#include <stddef.h>\n#include <stdio.h>\n" +
                       crc + "\n" + reducer + r"""
int main(void)
{
    for (uint32_t initial = 0; initial < 65536; initial++) {
        for (unsigned int byte = 0; byte < 256; byte++) {
            const uint8_t input = byte;
            uint16_t reference = initial ^ (byte << 8);
            for (unsigned int bit = 0; bit < 8; bit++) {
                reference = (reference << 1) ^ ((reference & 0x8000) ? 0x1021 : 0);
            }
            if (reference != crc16(initial, &input, 1)) return 1;
        }
    }
    for (int32_t value = -32768; value <= 32767; value++) {
        uint32_t normalized = value + 33290;
        if (reduce_residue(normalized) != normalized % 3329u) return 2;
    }
    for (uint32_t value = 0; value < 3329; value++) {
        uint32_t scaled = value * 2285;
        if (reduce_residue(scaled) != scaled % 3329u) return 3;
    }
    puts("PASS: all 16,777,216 CRC state/byte pairs, signed inputs, and inverse scale inputs");
    return 0;
}
""")
    exe = out / "bridge_math.exe"
    subprocess.run([args.cc, "-O2", str(harness), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
