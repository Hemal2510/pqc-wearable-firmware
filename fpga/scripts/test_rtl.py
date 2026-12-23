"""Run the checked-in RTL regressions in an isolated build directory."""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

from poly_reference import write_vectors

FPGA = Path(__file__).resolve().parents[1]


def run(args, build):
    subprocess.run(args, cwd=build, check=True, timeout=120)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=FPGA.parent / "build-rtl")
    parser.add_argument("benches", nargs="*", help="Optional testbench file stems")
    options = parser.parse_args()
    build = options.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    run([sys.executable, str(FPGA / "scripts/gen_golden_vectors.py"), str(build)], build)
    shutil.copyfile(FPGA / "tb/interface/controller_vectors_fips203.txt",
                    build / "controller_vectors.txt")
    write_vectors(build / "resident_poly.txt")
    rtl = sorted((FPGA / "rtl").rglob("*.v"))
    benches = sorted((FPGA / "tb").rglob("tb_*.v"))
    if options.benches:
        benches = [bench for bench in benches if bench.stem in options.benches]
        if {bench.stem for bench in benches} != set(options.benches):
            parser.error("Unknown testbench")
    for bench in benches:
        module = re.search(r"(?m)^module\s+(\w+)", bench.read_text()).group(1)
        output = build / (bench.stem + ".vvp")
        print(f"Running {bench.stem}", flush=True)
        run(["iverilog", "-g2012", "-I", FPGA / "rtl", "-I", bench.parent,
             "-s", module, "-o", output, bench, *rtl], build)
        run(["vvp", output], build)


if __name__ == "__main__":
    main()
