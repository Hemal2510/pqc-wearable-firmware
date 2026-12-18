"""Summarize valid experiment windows."""
import statistics


def summarize(values):
    values = sorted(values)
    if not values:
        return {"count": 0}
    index = .95 * (len(values) - 1)
    lower = int(index)
    fraction = index - lower
    upper = min(lower + 1, len(values) - 1)
    return {"count": len(values), "mean": statistics.mean(values),
            "median": statistics.median(values),
            "sample_stdev": statistics.stdev(values) if len(values) > 1 else None,
            "p95": values[lower] + fraction * (values[upper] - values[lower])}
