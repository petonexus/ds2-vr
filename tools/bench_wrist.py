"""Compare submitted wrist load states with the limits reported for each cargo read."""
import bench_data as data

STATES = ("normal", "warning", "over")  # core::WeightGaugeState


def kilograms(value):
    # The game publishes floats. Bound integers before any conversion to a float.
    return type(value) in (int, float) and abs(value) <= float.fromhex("0x1.fffffep+127")


def gauge(weight, capacity, warning):
    # Mirror WristCargo::Gauge before rounding the displayed kilograms.
    if weight >= capacity:
        return "over"
    if warning >= 0 and weight >= warning:
        return "warning"
    return "normal"


def reading(details):
    read = details.get("cargo_read_tick_ms")
    sent = details.get("submitted_tick_ms")
    if not (type(read) is int and type(sent) is int and 0 < read <= sent < 2**64 and sent-read <= 1000):
        return None
    kg, high, low, state = (details.get(key) for key in ("weight_kg", "capacity_kg", "warning_at_kg", "weight_state"))
    if kg is None and high is None:
        return None
    if any(value is not None and not kilograms(value) for value in (kg, high, low)):
        return None
    if (kg is not None and kg < 0) or (high is not None and high <= 0):
        return None
    if state is not None and not (type(state) is int and 0 <= state < len(STATES)):
        return None
    return read, sent, dict(weight_kg=kg, capacity_kg=high, warning_at_kg=low,
                            reported=STATES[state] if state is not None else None)


def wrist(lab, run, samples=False):
    result = dict(run=run, available=False, states=dict.fromkeys(STATES, 0), repeated=0, invalid=0, resets=0,
                  unclassified=0, mismatches=[], changes=[], lighter_returns=0)
    if samples:
        result["samples"] = []
    last_read = last_sent = 0
    last_values = previous = None
    counters = {}
    for item in data.telemetry(lab, run):
        if item is None:
            result["invalid"] += 1
            previous = None
            continue
        t, row = item
        monitor = row.get("wrist_monitor")
        if not isinstance(monitor, dict):
            monitor = {}
        # A restarted monitor may have advanced past the previous cargo clock before it is sampled.
        observed = {"tick": row.get("sample_tick_ms"), "submitted": monitor.get("submitted")}
        current_counts = {k: v for k, v in observed.items() if type(v) is int and 0 <= v < 2**64}
        if any(v < counters.get(k, 0) for k, v in current_counts.items()):
            last_read = last_sent = 0
            last_values = previous = None
            counters.clear()
            result["resets"] += 1
        counters.update(current_counts)
        details = monitor.get("last_details")
        if details is None:
            previous = None
            continue
        found = reading(details) if isinstance(details, dict) else None
        if not found:
            result["invalid"] += 1
            previous = None
            continue
        read, sent, values = found
        # The monitor retains the last submission after the hand is lowered.
        # Submitting the same cargo read again is not a second observation.
        if read == last_read and values == last_values and sent >= last_sent:
            last_sent = sent
            result["repeated"] += 1
            continue
        if read <= last_read or read < last_sent or sent <= last_sent:
            result["invalid"] += 1
            previous = None
            continue
        last_read, last_sent, last_values = read, sent, values
        current = dict(t=t, **values)
        if samples:
            result["samples"].append(current)
        if any(value is None for value in values.values()):
            result["unclassified"] += 1
            previous = None
            continue
        expected = gauge(current["weight_kg"], current["capacity_kg"], current["warning_at_kg"])
        if expected != current["reported"]:
            result["mismatches"].append(dict(expected=expected, **current))
            previous = None
            continue
        result["available"] = True
        result["states"][expected] += 1
        if previous and previous["reported"] != expected:
            delta = current["weight_kg"] - previous["weight_kg"]
            result["changes"].append(dict(t=t, previous_t=previous["t"], before=previous["reported"],
                                          after=expected, weight_delta_kg=round(delta, 6)))
            if expected == "normal" and delta < 0:
                result["lighter_returns"] += 1
        previous = current
    return result
