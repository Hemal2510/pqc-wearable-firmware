"""Summarize PASS captures while keeping profiles, operations and cache states separate."""
import argparse
import csv
from collections import defaultdict
from pathlib import Path
import re
import statistics as stats


PROFILES = ("B0", "B1-size", "B1-speed", "B2", "B3", "B4", "B5")
FIELDS = re.compile(r"(\w+)=([\w-]+)")
LEGACY = re.compile(r"\bKEM trial=")
PUBLIC = re.compile(r"\bB\d key=\d+ trial=")


def parse(profile, path):
    raw = path.read_text(encoding="utf-8", errors="replace")
    marker = "PASS FPGA ML-KEM-768" if profile in ("B0", "B2") else "PASS ML-KEM-768 public-data benchmark"
    if "FAIL" in raw or raw.count(marker) != 1:
        raise ValueError(f"{path}: expected one successful boot ending in {marker}")
    active = None
    seen = set()
    candidates_seen = set()
    for line in raw.splitlines():
        fields = dict(FIELDS.findall(line))
        if LEGACY.search(line) or PUBLIC.search(line):
            if active:
                yield active
            key = fields.get("key", "")
            trial = fields["trial"]
            role = fields.get("hw", fields.get("candidate"))
            phase = fields.get("phase", "encaps")
            identity = (key, trial, role, phase)
            if identity in seen:
                raise ValueError(f"{path}: duplicate sample {identity}")
            seen.add(identity)
            cache = "unsplit"
            if profile in ("B4", "B5") and role == "1":
                cache = "warm" if key in candidates_seen else "first_after_key_change"
                candidates_seen.add(key)
            active = dict(profile=profile, file=path.name, key=key, trial=trial,
                          role="candidate" if role == "1" else "control",
                          phase=phase, cache=cache,
                          latency_us=int(fields.get("kem_us", fields.get("total_us"))))
            active.update({name: int(value) for name, value in fields.items()
                           if name.endswith("_us") or name == "status"})
        elif "decode_hash_us=" in line:
            if active:
                yield active
            active = dict(profile=profile, file=path.name, key=fields["key"], trial="",
                          role="setup", phase="public_setup", cache="cold",
                          latency_us=int(fields["decode_hash_us"]) + int(fields["matrix_setup_us"]))
            active.update({name: int(value) for name, value in fields.items() if name.endswith("_us")})
        elif active and any(token in line for token in
                            ("FPGA bytes=", "prep_us=", "wait_us=", "load_ack_us=", "matrix_us=", "fpga_prepare_us=")):
            active.update({name: int(value) for name, value in fields.items()
                           if name.endswith("_us") or name in ("bytes", "frames", "polls", "errors", "jobs", "operations")})
    if active:
        yield active
    expected = 24 if profile in ("B0", "B2") else 60
    if len(seen) != expected:
        raise ValueError(f"{path}: expected {expected} operation samples, found {len(seen)}")


def write_csv(path, rows):
    fields = list(dict.fromkeys(key for row in rows for key in row))
    with path.open("w", newline="", encoding="utf-8") as target:
        writer = csv.DictWriter(target, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("uart", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    rows = []
    for profile in PROFILES:
        captures = sorted((args.uart / profile).glob("*.log"))
        if not captures:
            print(f"Missing {profile} UART capture")
        for capture in captures:
            rows.extend(parse(profile, capture))
    if not rows:
        parser.exit(1, "No physical samples processed.\n")
    args.out.mkdir(parents=True, exist_ok=True)
    write_csv(args.out / "samples.csv", rows)

    grouped = defaultdict(list)
    labels = ("profile", "role", "phase", "cache")
    for row in rows:
        if row.get("status", 0) or row.get("errors", 0):
            continue
        for key, value in row.items():
            if key.endswith("_us") or key in ("bytes", "frames", "polls"):
                grouped[tuple(row[label] for label in labels) + (key,)].append(value)
    summaries = [dict(zip((*labels, "metric"), group), count=len(values), minimum=min(values),
                      maximum=max(values), mean=stats.mean(values), median=stats.median(values),
                      sample_stdev=stats.stdev(values) if len(values) > 1 else "")
                 for group, values in grouped.items()]
    write_csv(args.out / "summary.csv", summaries)
    bars = [row for row in summaries if row["role"] == "candidate" and
            row["phase"] == "encaps" and row["metric"] == "latency_us"]
    if bars:
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(figsize=(9, max(3, len(bars) * .4)))
        ax.barh([f'{row["profile"]} {row["cache"]}' for row in bars],
                [row["median"] / 1000 for row in bars])
        ax.set(xlabel="Median encapsulation latency (ms)", title="Physical UART captures")
        fig.tight_layout()
        fig.savefig(args.out / "encapsulation.png", dpi=160)


if __name__ == "__main__":
    main()
