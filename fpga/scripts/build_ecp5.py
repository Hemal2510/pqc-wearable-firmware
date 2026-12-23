"""Build the OrangeCrab 25F speed grade -6 diagnostic image offline."""
import argparse
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build-fpga")
    parser.add_argument("--fabric-mhz", type=int, choices=(12, 24), default=12)
    parser.add_argument("--pipeline", action="store_true")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--synth-only", action="store_true")
    options = parser.parse_args()
    output = options.out.resolve()
    output.mkdir(parents=True, exist_ok=True)
    sources = sorted((ROOT / "fpga/rtl").rglob("*.v"))
    script = output / "synth.ys"
    for source in [*sources, ROOT / "fpga/rtl/params.vh"]:
        staged = output / source.relative_to(ROOT / "fpga")
        staged.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, staged)
    inputs = " ".join(source.relative_to(ROOT / "fpga").as_posix() for source in sources)
    script.write_text(f'read_verilog -I rtl {inputs}\n'
                      f'chparam -set CLK_DIV_BIT {1 if options.fabric_mhz == 12 else 0} '
                      f'-set PIPELINED {int(options.pipeline)} ntt_top\n'
                      'synth_ecp5 -top ntt_top -json ntt_top.json\n')
    versions = {}
    for tool, flag in (("yosys", "-V"), ("nextpnr-ecp5", "--version"), ("ecppack", "--version")):
        result = subprocess.run([tool, flag], capture_output=True, text=True, check=True)
        versions[tool] = (result.stdout + result.stderr).strip()
    (output / "tools.json").write_text(json.dumps(versions, indent=2) + "\n")
    subprocess.run(["yosys", "-Q", "-q", "-l", "yosys.log", "-s", script],
                   cwd=output, check=True)
    if options.synth_only:
        return
    constraints = ROOT / "fpga/tests/orangecrab-ntt-top/ntt_top_diag.pcf"
    subprocess.run(["nextpnr-ecp5", "--25k", "--package", "CSFBGA285", "--speed", "6",
                    "--json", "ntt_top.json", "--lpf", constraints, "--freq", str(options.fabric_mhz),
                    "--router", "router2", "--seed", str(options.seed), "--log", "nextpnr.log",
                    "--report", "timing.json", "--textcfg", "ntt_top.config"],
                   cwd=output, check=True)
    subprocess.run(["ecppack", "--compress", "--freq", "38.8", "--input", "ntt_top.config",
                    "--bit", "ntt_top.bit"], cwd=output, check=True)
    digest = hashlib.sha256((output / "ntt_top.bit").read_bytes()).hexdigest()
    (output / "ntt_top.sha256").write_text(f"{digest}  ntt_top.bit\n")
    print(f"Bitstream SHA-256 {digest}")


if __name__ == "__main__":
    main()
