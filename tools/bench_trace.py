"""Correlate issued D3D12 copies by recorded picture ID, without inferring an OpenXR submission."""
import csv
from collections import Counter, defaultdict
from dataclasses import dataclass

import bench_data as data
import bench_pairs
from bench_series import PASS_CLOCKS, gpu_timing, gpu_window


@dataclass
class Copy:
    record: float
    execute: float
    duration: float


def read_copies(path, begin, end):
    rings, blits = defaultdict(list), defaultdict(list)
    unassigned = Counter()
    screens = Counter()
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.DictReader(stream)
        if not (PASS_CLOCKS | {"token"}).issubset(rows.fieldnames or ()):
            raise ValueError("trace needs calibrated timestamps and picture IDs")
        for row in rows:
            name = row["pass"]
            record = data.finite(row["record_start_ms"])
            if record >= end:
                continue
            if name not in ("ring", "blit", "screen", "flat-blit"):
                if begin <= record:
                    unassigned[name] += 1
                continue
            token = int(row["token"])
            if token <= 0:
                raise ValueError(f"invalid picture ID for {name}")
            if name in ("screen", "flat-blit"):
                if begin <= record:
                    screens[name] += 1
                continue
            if name == "blit" and record < begin:
                continue
            _, execute, duration = gpu_timing(row, record)
            (rings if name == "ring" else blits)[token].append(Copy(record, execute, duration))
    return rings, blits, screens, unassigned


def correlate(rings, blits, begin, end):
    selected = {token for token, rows in rings.items() if any(row.record >= begin for row in rows)}
    duplicates = sorted(token for token, rows in rings.items() if token in blits and len(rows) != 1)
    matches, earlier, missing, inverted = [], [], [], []
    for token, drawings in sorted(blits.items()):
        if token not in rings:
            missing.append(token)
            continue
        if token in duplicates:
            continue
        ring = rings[token][0]
        if ring.record < begin:
            earlier.append(token)
            continue
        blit = min(drawings, key=lambda draw: draw.record)
        if blit.record < ring.record:
            inverted.append(token)
            continue
        fits = (ring.execute + ring.duration <= blit.execute and blit.execute + blit.duration <= end)
        matches.append(dict(id=token, record_to_record_ms=blit.record - ring.record,
                            gpu_complete_to_blit_ms=blit.execute - ring.execute - ring.duration if fits else None))
    # Classify only copies in the CSV. Gaps in numeric IDs can include screens, omitted traces or other presentations.
    missed = selected - blits.keys()
    lo, hi = (matches[0]["id"], matches[-1]["id"]) if matches else (0, 0)
    between = sorted(i for i in missed if lo < i < hi)
    leading = sorted(i for i in missed if i < lo)
    tail = sorted(i for i in missed if i > hi) if matches else []
    return dict(matches=matches, earlier=earlier, not_recorded=missing, ambiguous_producer=duplicates, inverted=inverted,
                between_unblitted=between, leading_unblitted=leading, tail_unblitted=tail,
                unbounded_unblitted=sorted(missed) if not matches else [])


def trace(lab, key, section):
    path = data.evidence(lab, key)
    result = data.record(path)
    try:
        states, clocks, _ = gpu_window(path.parent, result["trial"], section)
        if not all(data.numeric(t) for t in clocks) or any(b <= a for a, b in zip(clocks, clocks[1:])):
            raise ValueError("invalid section clock")
        bench_pairs.check_identity(states)
        begin, end = clocks[0], clocks[-1]
        rings, blits, screens, unassigned = read_copies(path.with_name("passes.csv"), begin, end)
    except (AttributeError, IndexError, KeyError, TypeError) as exc:
        raise ValueError("malformed pair trace") from exc
    matches = correlate(rings, blits, begin, end)
    counts = dict(stereo_ring=sum(row.record >= begin for rows in rings.values() for row in rows),
                  stereo_blit=sum(map(len, blits.values())), matched=len(matches["matches"]),
                  duplicate_blits=sum(len(rows) - 1 for rows in blits.values()), earlier=len(matches["earlier"]),
                  not_recorded=len(matches["not_recorded"]), between_unblitted=len(matches["between_unblitted"]),
                  tail_unblitted=len(matches["tail_unblitted"]), screen_ring=screens["screen"], screen_blit=screens["flat-blit"])
    report = bench_pairs.deltas(states[0], states[-1], ("stereo_unique", "stereo_reused", "heads_named", "heads_guessed",
                                                       "present_gaps", "projection_gaps", "interval_errors", "skipped"))
    return dict(id=key, section=section, seconds=(end - begin)/1000, counts=counts, projection_counters=report,
                pair_path=bench_pairs.path_activity(states),
                pose_age_p95_pulses=bench_pairs.pose_age(states), unassigned_pass_samples=dict(unassigned), **matches,
                scope="IDs join recorded ring and blit commands. Unmatched IDs are trace observations. "
                      "Eye passes have no picture IDs. OpenXR submission and pose attribution need separate evidence.")
