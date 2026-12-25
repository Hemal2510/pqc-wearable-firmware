"""Run the checked-in RTL regressions in an isolated build directory."""
import argparse
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

from poly_reference import write_inverse_vectors, write_vectors

FPGA = Path(__file__).resolve().parents[1]


def run(args, build):
    subprocess.run(args, cwd=build, check=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=FPGA.parent / "build-rtl")
    parser.add_argument("--exhaustive-barrett", action="store_true")
    parser.add_argument("--pipeline", action="store_true")
    parser.add_argument("--fabric-mhz", type=int, choices=(12, 24), default=12)
    parser.add_argument("--acvp-encap", type=Path)
    parser.add_argument("benches", nargs="*", help="Optional testbench file stems")
    options = parser.parse_args()
    build = options.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    run([sys.executable, str(FPGA / "scripts/gen_golden_vectors.py"), str(build)], build)
    shutil.copyfile(FPGA / "tb/interface/controller_vectors_fips203.txt",
                    build / "controller_vectors.txt")
    write_vectors(build / "resident_poly.txt")
    write_inverse_vectors(build / "inverse_poly.txt")
    with (build / "keccak_fips202.hex").open("w", encoding="ascii") as stream:
        for algorithm, rate in ((hashlib.sha3_256, 136), (hashlib.sha3_512, 72),
                                (hashlib.shake_128, 168), (hashlib.shake_256, 136)):
            for length in (0, rate, 1184):
                sponge = algorithm(bytes((137 * i + 23) & 255 for i in range(length)))
                digest = sponge.digest() if sponge.digest_size else sponge.digest(232)
                stream.writelines(f"{byte:02x}\n" for byte in digest)
    rtl = sorted((FPGA / "rtl").rglob("*.v"))
    benches = sorted((FPGA / "tb").rglob("tb_*.v"))
    if options.acvp_encap:
        run([sys.executable, str(FPGA / "scripts/matrix_acvp.py"),
             str(options.acvp_encap.resolve()), str(build / "matrix_acvp.hex")], build)
    else:
        benches = [bench for bench in benches if bench.stem not in {"tb_matrix_acvp", "tb_full_acvp"}]
    if options.benches:
        benches = [bench for bench in benches if bench.stem in options.benches]
        if {bench.stem for bench in benches} != set(options.benches):
            parser.error("Unknown testbench")
    if options.exhaustive_barrett:
        for value in range(1 << 24):
            estimate = (value * 5039) >> 24
            remainder = (value - estimate * 3329) & 8191
            reduced = remainder - 3329 if remainder >= 3329 else remainder
            if reduced != value % 3329:
                raise AssertionError(f"Barrett fixed-width model failed for {value}")
        print("PASS: exhaustive 24-bit Barrett fixed-width model", flush=True)
    for bench in benches:
        module = re.search(r"(?m)^module\s+(\w+)", bench.read_text()).group(1)
        output = build / (bench.stem + ".vvp")
        print(f"Running {bench.stem}", flush=True)
        params = []
        if bench.stem in {"tb_spi_poly", "tb_resident_poly", "tb_ntt_top_spi"}:
            params = [f"-P{module}.PIPELINED={int(options.pipeline)}",
                      f"-P{module}.CLK_DIV_BIT={1 if options.fabric_mhz == 12 else 0}"]
        run(["iverilog", "-g2012", "-I", FPGA / "rtl", "-I", bench.parent,
             "-s", module, *params, "-o", output, bench, *rtl], build)
        run(["vvp", output], build)


if __name__ == "__main__":
    main()
