"""Read and preserve current traces in an explicit, unit-normalized CSV format."""
import csv

FIELDS = ("time_s", "current_ua", "digital")


def read_samples(path, time_column, current_column, digital_column,
                 time_scale, current_scale):
    with path.open(newline="", encoding="utf-8-sig") as stream:
        rows = csv.DictReader(stream)
        required = {time_column, current_column}
        if digital_column:
            required.add(digital_column)
        if not required.issubset(rows.fieldnames or []):
            raise ValueError(f"expected CSV columns {sorted(required)}")
        for row in rows:
            try:
                timestamp = float(row[time_column]) * time_scale
                current = float(row[current_column]) * current_scale
                digital = int(row[digital_column], 0) if digital_column else 0
            except (ValueError, TypeError) as exc:
                raise ValueError(f"invalid sample at CSV line {rows.line_num}") from exc
            yield timestamp, current, digital
