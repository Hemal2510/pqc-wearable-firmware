"""Integrate current over digital gate windows using a sample-and-hold model."""
import math
from dataclasses import dataclass


@dataclass
class Window:
    start_s: float
    end_s: float
    samples: int
    charge_uc: float
    peak_ua: float
    valid: bool

    def metrics(self, voltage):
        duration = self.end_s - self.start_s
        mean_current = self.charge_uc / duration if duration > 0 else None
        return dict(vars(self), duration_s=duration, mean_ua=mean_current,
                    energy_uj=self.charge_uc * voltage,
                    mean_power_uw=None if mean_current is None else mean_current * voltage)


def integrate(samples, sample_rate, bit=None):
    """Yield one result per window, including clipped and missing-sample windows."""
    if not math.isfinite(sample_rate) or sample_rate <= 0:
        raise ValueError("sample rate must be positive")
    period = 1 / sample_rate
    previous = None
    window = None
    for timestamp, current, digital in samples:
        if not all(map(math.isfinite, (timestamp, current))) or not 0 <= digital <= 255:
            raise ValueError("invalid sample")
        if previous is not None:
            old_time, old_current = previous
            delta = timestamp - old_time
            if delta <= 0:
                raise ValueError("sample timestamps must increase")
            if window is not None:
                window.end_s = timestamp
                if delta > 1.5 * period:
                    window.valid = False
                else:
                    window.charge_uc += old_current * delta
        active = bit is None or bool(digital & (1 << bit))
        if not active and window is not None:
            yield window
            window = None
        if active:
            if window is None:
                window = Window(timestamp, timestamp, 0, 0, current,
                                bit is None or previous is not None)
                if previous is not None and timestamp - previous[0] > 1.5 * period:
                    window.valid = False
            window.samples += 1
            window.peak_ua = max(window.peak_ua, current)
        previous = timestamp, current
    if window is not None:
        if bit is None:
            window.end_s += period
            window.charge_uc += previous[1] * period
        else:
            window.valid = False
        yield window
