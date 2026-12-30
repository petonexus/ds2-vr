"""Compare first active truck scans from a saved Dev trial. Run with one or more result.json paths.

Positive angles are left of world +Y. Turns compare each pulse to the first one in this trial.
The turn since idle compares the idle baseline with the first active sample. The samples
do not establish the exact launch instant, the direction of the visible mesh or a successful entry.
"""
import argparse
import json
import math
from pathlib import Path


def number(value):
    try:
        return type(value) in (int, float) and math.isfinite(value)
    except OverflowError:
        return False


def delta(a, b):
    return round(math.remainder(a - b, 360), 5)


def pulse(first):
    if number(first.get("pulse_deg")):
        return first["pulse_deg"]
    # Earlier Dev recordings only recognized unit vectors. The truck also uses a scale near 512.
    x, y, z = (first.get("pulse_raw_" + axis) for axis in "xyz")
    if all(map(number, (x, y, z))):
        for scale in (1, 512):
            if abs(math.hypot(x, y, z) / scale - 1) < .02 and math.hypot(x, y) / scale >= .05:
                return math.degrees(math.atan2(-x, y))
    raise ValueError("missing or invalid pulse direction")


def side(entry):
    if not isinstance(entry, dict):
        return None
    lateral = entry.get("lateral_m")
    if number(lateral) and abs(lateral) > .35:
        expected = "right" if lateral > 0 else "left"
        if entry.get("side") == expected:
            return expected


def sample(record, key, active):
    view = record.get(key)
    if (not isinstance(view, dict) or view.get("ok") is not True or view.get("running") is not active or
            type(view.get("scans")) is not int or type(view.get("view_age_ms")) is not int or
            not 0 <= view["view_age_ms"] <= 100 or not number(view.get("truck_deg"))):
        raise ValueError(f"missing, stale or invalid {key} view")
    return view


def rows(log):
    observations = list(log["observations"])
    if log.get("reverse") and log["reverse"] not in observations:
        observations.insert(1, log["reverse"])
    entries = log.get("entries") or []
    if not observations:
        raise ValueError("no truck scan recorded")
    result = []
    for index, record in enumerate(observations):
        if not isinstance(record, dict) or record.get("first_fresh", True) is not True:
            raise ValueError("the first active sample was not fresh")
        before = sample(record, "baseline", False)
        first = sample(record, "first", True)
        count = first["scans"]
        if count != before["scans"] + 1 or (index and count <= result[-1]["scans"]):
            raise ValueError("the counter does not establish a new pulse")
        truck, direction = first["truck_deg"], pulse(first)
        if not index:
            start, original = truck, direction
        # Door trials have one approach per pulse. A drive has one approach, or starts seated.
        entry = log.get("approach")
        if entries:
            entry = entries[index] if index < len(entries) else None
        row = dict(scans=count, side=side(entry), truck_turn_deg=delta(truck, start),
                   turn_since_idle_deg=delta(truck, before["truck_deg"]),
                   pulse_turn_deg=delta(direction, original))
        for axis in ("truck", "camera", "head", "sensor", "target"):
            heading = first.get(axis + "_deg")
            row[f"pulse_from_{axis}_deg"] = delta(direction, heading) if number(heading) else None
        result.append(row)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    for index, path in enumerate(parser.parse_args().paths, 1):
        try:
            data = json.loads(path.read_text(encoding="utf-8-sig"))
            report = rows(data["numbers"]["cabscan"])
        except (OSError, KeyError, TypeError, ValueError) as exc:
            parser.error(f"trial {index}: {exc}")
        print(json.dumps(dict(trial=index, pulses=report)))


if __name__ == "__main__":
    main()
