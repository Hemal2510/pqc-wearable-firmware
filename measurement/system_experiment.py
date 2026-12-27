"""Summarize validation events on the server's monotonic time base."""
import json
import math
from collections import Counter

from statistical_analysis import summarize


def summarize_server_events(lines):
    counts = Counter()
    link = Counter()
    accepted_bytes = 0
    reassembly = []
    validation = []
    for line_number, line in enumerate(lines, 1):
        try:
            event = json.loads(line)
            if event.get("kind") == "link":
                stage = event["stage"]
                if stage not in {"connecting", "connected", "subscribed", "watch_key_received",
                                 "server_key_sent", "disconnected", "connection_error"}:
                    raise ValueError("unknown link stage")
                if type(event["monotonic_ns"]) is not int or event["monotonic_ns"] < 0:
                    raise ValueError("invalid link timestamp")
                if not isinstance(event["address"], str) or not event["address"]:
                    raise ValueError("invalid link address")
                link[stage] += 1
                continue
            status = event["status"]
            received = event["received_monotonic_ns"]
            decision = event["decision_monotonic_ns"]
            size = event["packet_bytes"]
            elapsed = event["reassembly_s"]
            if status not in {"accepted", "invalid", "sequence_rejected", "auth_rejected", "state_rejected"}:
                raise ValueError("unknown status")
            if not all(type(value) is int for value in (received, decision, size)):
                raise ValueError("expected integer timestamp and byte counts")
            if received < 0 or decision < received or size < 0:
                raise ValueError("invalid timestamp or packet size")
            if not math.isfinite(elapsed) or elapsed < 0:
                raise ValueError("invalid reassembly duration")
            if status == "accepted" and event["signature_verified"] is not True:
                raise ValueError("accepted event lacks signature verification")
        except (AttributeError, KeyError, TypeError, ValueError) as exc:
            raise ValueError(f"invalid server event on line {line_number}: {exc}") from exc
        counts[status] += 1
        if status == "accepted":
            accepted_bytes += size
            reassembly.append(elapsed)
            validation.append((decision - received) / 1e9)

    total = counts.total()
    return {
        "outcomes": dict(counts),
        "link_events": dict(link),
        "completed_reassemblies": total,
        "accepted_bytes": accepted_bytes,
        "acceptance_fraction": counts["accepted"] / total if total else None,
        "accepted_reassembly_s": summarize(reassembly),
        "accepted_server_validation_s": summarize(validation),
    }
