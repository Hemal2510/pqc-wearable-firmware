"""Check the pinned ML-KEM API or the staged public cache against NIST ACVP."""
import argparse
import json
from pathlib import Path
import subprocess


OPERATIONS = {
    None: (1, ("d", "z", "ek", "dk")),
    "encapsulation": (2, ("ek", "m", "c", "k")),
    "decapsulation": (3, ("dk", "c", "k")),
    "encapsulationKeyCheck": (4, ("ek",)),
    "decapsulationKeyCheck": (5, ("dk",)),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("vectors", type=Path, nargs="+")
    args = parser.parse_args()
    payload = bytearray()
    counts = {}
    for path in args.vectors:
        for group in json.loads(path.read_text())["testGroups"]:
            if group["parameterSet"] != "ML-KEM-768":
                continue
            op, fields = OPERATIONS[group.get("function")]
            counts[op] = 0
            for test in group["tests"]:
                payload.extend((op, bool(test.get("testPassed", True))))
                payload.extend(int(test["tcId"]).to_bytes(2, "little"))
                for field in fields:
                    raw = bytes.fromhex(test[field])
                    payload.extend(len(raw).to_bytes(2, "little"))
                    payload.extend(raw)
                counts[op] += 1
    subprocess.run([str(args.exe.resolve())], input=payload, check=True)
    print(f"PASS: {sum(counts.values())} NIST ACVP cases, operation counts {counts}")


if __name__ == "__main__":
    main()
