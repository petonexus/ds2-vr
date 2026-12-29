"""Compare matched archived measurements in both orders."""
import csv
import math
import re
from statistics import median

import bench_data as data
import pair_rate
from bench_pairs import check_identity, identity, interval, observed_memory, pose_age, read_cadence, reference_profile

CONTROL_FIELDS = ("host_commit", "scene", "scene_sha256", "trial_sha256", "graphics_sha256",
                  "profile", "views", "ready", "full", "burst_frames")
MEASUREMENT_FAULTS = ("invalid_projection", "interval_errors", "xr_failures", "xr_empty",
                      "heads_guessed", "gpu_retries", "skipped")
WEAPON_SECTIONS = ("holstered", "aimed", "firing", "aimed_after", "holstered_after")
HIGHER_IS_BETTER = ("fresh_hz",)
RATE_METRICS = HIGHER_IS_BETTER + ("projection_gaps_per_minute", "present_gaps_per_minute", "camera_p95_ms")
BLOCKS = {"controls": "aa", "aba": "aba", "bab": "bab", "confirm": "ab"}
GUARDS = RATE_METRICS + ("camera_max_ms", "vram_peak_mb", "pose_age_p95_pulses", "recorded_pass_ms_per_fresh")
PASS_CLOCKS = {"pass", "record_start_ms", "batch_ms", "submit_to_pass_us", "gpu_us"}


def gpu_timing(row, record):
    duration = data.finite(row["gpu_us"]) / 1000
    submit = data.finite(row["batch_ms"])
    execute = submit + data.finite(row["submit_to_pass_us"]) / 1000
    if duration <= 0 or submit < record or execute < submit:
        raise ValueError("invalid GPU execution clock")
    return submit, execute, duration


def pass_times(path, name, begin, end):
    with path.open(encoding="utf-8-sig", newline="") as source:
        rows = csv.DictReader(source)
        if not PASS_CLOCKS.issubset(rows.fieldnames or ()):
            raise ValueError("calibrated GPU timing columns missing")
        values = []
        outside = []
        for row in rows:
            if row["pass"] != name:
                continue
            start = data.finite(row["record_start_ms"])
            if begin <= start < end:
                _, execution, duration = gpu_timing(row, start)
                if execution + duration > end:
                    outside.append(duration)
                    continue
                values.append(duration)
    if not values:
        raise ValueError(f"no GPU samples for pass {name}")
    return values, outside


def gpu_window(path, trial, section):
    if trial == "gpucost":
        measure = data.read(path / "measure.json")
        matches = [s for s in measure["sections"] if s["name"] == section]
        if len(matches) != 1:
            raise ValueError("need one matching section in measure.json")
        start, end = (matches[0][k] for k in ("start", "end"))
        states = measure["states"]
        if not (type(start) is int and type(end) is int and 0 <= start < end < len(states)):
            raise ValueError("invalid section sample range")
        window = states[start:end+1]
        return window, [row["qpc_marker_ms"] for row in window], (measure.get("pulse"), measure.get("exit_pulse"))
    if trial == "weaponclock" and section in WEAPON_SECTIONS:
        record = data.read(path / f"{section}.json")
        a, b = record["first"], record["last"]
        return [a["vr"], b["vr"]], [a["qpc_ms"], b["qpc_ms"]], (None, None)
    raise ValueError("GPU comparison needs gpucost or a known weaponclock section")


def measure_section(path, trial, metric, section):
    states, times, pulses = gpu_window(path, trial, section)
    if not all(data.numeric(t) for t in times) or any(b <= a for a, b in zip(times, times[1:])):
        raise ValueError("invalid section clock")
    check_identity(states)
    a, b, start, end = states[0], states[-1], times[0], times[-1]
    profile = identity(a)
    for before, after in zip(states, states[1:]):
        piece, reason = interval(before, after, profile, identity(after))
        if reason:
            raise ValueError(reason)
        if any(piece[k] is None or piece[k] for k in MEASUREMENT_FAULTS):
            raise ValueError("section contains tracking, GPU or runtime errors or lacks those counters")
    counts, _ = interval(a, b, profile, profile)
    if not reference_profile(profile):
        raise ValueError("not the reference 45/90 stereo profile")
    checked = [isinstance(pulse, dict) and pulse.get("dlss") is True and pair_rate.reference_renderer(pulse)
               for pulse in pulses]
    if (trial == "gpucost" and not checked[0]) or any(p is not None and not ok for p, ok in zip(pulses, checked)):
        raise ValueError("missing or incompatible reference DLSS atlas")
    verified_atlas = all(checked)
    seconds = (end - start) / 1000
    result = dict(seconds=seconds, start=start, end=end, fresh=counts["stereo_unique"], reused=counts["stereo_reused"],
                  control_profile=profile, reference_renderer=verified_atlas,
                  secondary=secondary(counts, seconds, vram_peak_mb=observed_memory(states),
                                      pose_age_p95_pulses=pose_age(states)))
    if metric.startswith("gpu:"):
        if not result["fresh"]:
            raise ValueError("the section delivered no new pairs")
        values, outside = pass_times(path / "passes.csv", metric[4:], start, end)
        # Commands issued in this section remain part of its workload even when the GPU drains later.
        result["secondary"]["recorded_pass_ms_per_fresh"] = (math.fsum(values) + math.fsum(outside)) / result["fresh"]
        return dict(value=median(values), samples=len(values), outside_gpu_window=len(outside),
                    outside_gpu_ms=math.fsum(outside), **result)
    return dict(value=rate_value(counts, seconds, metric), **result)


def rate_value(counts, seconds, metric):
    if metric == "fresh_hz":
        return counts["stereo_unique"] / seconds
    field = metric.removesuffix("_per_minute")
    if counts[field] is None:
        raise ValueError(f"missing {field}")
    return counts[field] * 60 / seconds


def secondary(counts, seconds, **fields):
    for metric in RATE_METRICS[:3]:
        field = "stereo_unique" if metric == "fresh_hz" else metric.removesuffix("_per_minute")
        fields[metric] = rate_value(counts, seconds, metric) if counts[field] is not None else None
    return fields


def measure_rate(path, trial, metric):
    if trial not in ("cadence", "sustained"):
        raise ValueError("rate comparison needs cadence or sustained evidence")
    read = read_cadence(path, trial)
    counts = read["counts"]
    if (counts is None or not read["reference_renderer"]
            or set(read["source"]["issues"]) - {"fresh", "window", "gap"}
            or any(counts[k] is None or counts[k] for k in MEASUREMENT_FAULTS)):
        raise ValueError("incomplete or incompatible reference cadence evidence")
    seconds = read["seconds"]
    if metric == "camera_p95_ms":
        # Compute the percentile across camera intervals, including minute boundaries.
        value = read["secondary"][metric]
    else:
        value = rate_value(counts, seconds, metric)
    return dict(value=value, samples=len(read["source"]["minutes"]) * 60, seconds=seconds,
                fresh=counts["stereo_unique"], reused=counts["stereo_reused"], control_profile=read["control_profile"],
                source_accepted=read["source"]["accepted"], delivery_accepted=read["delivery"]["accepted"], reference_renderer=True,
                measurement_sources=read["measurement_sources"], secondary=secondary(counts, seconds, **read["secondary"]))


def attempt(lab, key, metric, section):
    path = data.evidence(lab, key)
    row = data.record(path)
    ctx = row.get("context", {})
    if (row["outcome"] not in ("passed", "failed") or row.get("cleanup") or row.get("also")
            or row.get("looks") or ctx.get("burst_frames")
            or not data.consistent(row, path.parent.name) or not data.known_build(ctx)
            or not ctx.get("host_commit") or not ctx.get("scene") or not ctx.get("profile")):
        raise ValueError("trial did not finish with stable provenance, without capture and with clean restoration")
    if section is not None:
        measured = measure_section(path.parent, row["trial"], metric, section)
    else:
        measured = measure_rate(path, row["trial"], metric)
    if row["outcome"] == "failed":
        failed_checks = [c.get("text") for c in row.get("expectations", []) if not c["ok"]]
        # A legitimately slow control is measurable. Any other failed check invalidates this comparison.
        if (section is not None or measured["source_accepted"] or len(failed_checks) != 1
                or not isinstance(failed_checks[0], str) or row.get("why") != failed_checks[0]
                or not failed_checks[0].startswith("steady 45 Hz failed on ")):
            raise ValueError("functional or unverified trial failure")
    run, _, item = key.partition("/")
    return dict(id=key, run=run, sequence=int(item.partition("-")[0]), trial=row["trial"], outcome=row["outcome"],
                dll_sha256=ctx["dll_sha256"], control={k: ctx.get(k) for k in CONTROL_FIELDS}, **measured)


def measure_order(records, sign, a_outside):
    first, center, last = (r["value"] for r in records)
    edge = (first + last) / 2
    return dict(gain=sign * ((center - edge) if a_outside else (edge - center)),
                spread=abs(last - first))


def comparison_issues(arms, records, section, reopen_each):
    a, b, _ = arms["aba"]
    versions = {"a": records[a]["dll_sha256"], "b": records[b]["dll_sha256"]}
    if versions["a"] == versions["b"]:
        yield "A and B must be distinct DLLs"
    reference = records[a]
    duration_allowance = max(.05, reference["seconds"] * .03) if section is not None else .20
    previous_end = None
    all_runs = [r["run"] for r in records.values()]
    if reopen_each and len(set(all_runs)) != len(all_runs):
        yield "reopen-each requires a new game session for every trial"
    for name, labels in BLOCKS.items():
        if name not in arms:
            continue
        ids = arms[name]
        rows = [records[key] for key in ids]
        chronology = [(r["run"], r["sequence"]) for r in rows]
        if any(right <= left for left, right in zip(chronology, chronology[1:])):
            yield f"{name}: trial IDs are not in chronological order"
        if previous_end is not None and previous_end >= min(chronology):
            yield f"{name}: blocks interleave or are out of sequence"
        previous_end = max(chronology)
        if not reopen_each and len({r["run"] for r in rows}) != 1:
            yield f"{name}: one game session per block is required unless --reopen-each is selected"
        for role, r in zip(labels, rows):
            if r["dll_sha256"] != versions[role]:
                yield f"{r['id']}: wrong DLL for {role.upper()}"
            if any(r[k] != reference[k] for k in ("trial", "control", "control_profile")):
                yield f"{r['id']}: different scene, host, script, graphics or profile"
            if r.get("measurement_sources") != reference.get("measurement_sources"):
                yield f"{r['id']}: different cadence measurement source hashes"
            if not reference["seconds"] - duration_allowance <= r["seconds"] <= reference["seconds"] + duration_allowance:
                yield f"{r['id']}: different measurement duration"
    if "confirm" in arms:
        discovery = {records[k]["run"] for name, ids in arms.items() if name != "confirm" for k in ids}
        if records[arms["confirm"][0]]["run"] <= max(discovery):
            yield "confirmation must follow discovery in a new game session"


def guard_results(records, baseline, primary):
    controls = [r for r in records.values() if r["dll_sha256"] == baseline]
    candidates = [r for r in records.values() if r["dll_sha256"] != baseline]
    shortest = min(r["seconds"] for r in records.values())
    regressions, missing = [], []
    for metric in GUARDS:
        if metric == primary:
            continue
        values = [r["secondary"].get(metric) for r in controls]
        treated = [r["secondary"].get(metric) for r in candidates]
        if None in values or None in treated:
            missing.append(metric)
            continue
        sign = 1 if metric in HIGHER_IS_BETTER else -1
        resolution = 1 / shortest if metric == "fresh_hz" else 60 / shortest if metric.endswith("_per_minute") else 0
        floor = max(max(values) - min(values), resolution)
        worst_control = min(sign * value for value in values)
        for candidate, value in zip(candidates, treated):
            if worst_control - sign * value > floor:
                regressions.append(dict(id=candidate["id"], metric=metric, value=value,
                                        worst_control=sign * worst_control, noise_floor=floor))
    return regressions, missing


def compare(lab, metric, section, resolution, aba, bab=None, controls=None, confirm=None, reopen_each=False):
    gpu = bool(re.fullmatch(r"gpu:[a-zA-Z0-9_-]+", metric))
    if (not (gpu or metric in RATE_METRICS) or (gpu and section is None)
            or (metric == "camera_p95_ms" and section is not None)):
        raise ValueError("choose a rate metric, a GPU pass with --section, or camera_p95_ms for cadence evidence")
    if not data.numeric(resolution) or resolution <= 0:
        raise ValueError("measurement resolution must be finite and positive")
    arms = {k: v for k, v in dict(aba=aba, bab=bab, controls=controls, confirm=confirm).items() if v}
    ids = [key for group in arms.values() for key in group]
    if len(set(ids)) != len(ids):
        return dict(status="invalid", issues=["each arm requires a distinct trial"])
    records, issues = {}, []
    for key in ids:
        try:
            records[key] = attempt(lab, key, metric, section)
        except (AttributeError, IndexError, KeyError, OSError, TypeError, ValueError, ZeroDivisionError) as exc:
            issues.append(f"{key}: {exc}")
    if not issues:
        issues.extend(comparison_issues(arms, records, section, reopen_each))
    if issues:
        return dict(status="invalid", issues=issues)
    sign = 1 if metric in HIGHER_IS_BETTER else -1
    orders = {name: measure_order([records[k] for k in arms[name]], sign, name == "aba")
              for name in ("aba", "bab") if name in arms}
    for name in ("controls", "confirm"):
        if name in arms:
            a, b = (records[k]["value"] for k in arms[name])
            orders[name] = dict(spread=abs(b - a)) if name == "controls" else dict(gain=sign * (b - a))
    limit = max(resolution, *(v["spread"] for v in orders.values() if "spread" in v))
    # A difference of less than one counted event cannot establish a rate change.
    if metric == "fresh_hz" or metric.endswith("_per_minute"):
        limit = max(limit, (1 if metric == "fresh_hz" else 60) / min(r["seconds"] for r in records.values()))
    regressions, unchecked = guard_results(records, records[aba[0]]["dll_sha256"], metric)
    atlas_checked = all(r["reference_renderer"] for r in records.values())
    helpers_checked = all(r.get("measurement_sources") for r in records.values()) if section is None else True
    if not atlas_checked:
        unchecked.append("renderer at both endpoints")
    if not helpers_checked:
        unchecked.append("cadence measurement source hashes")
    status = "diagnostic"
    if len(arms) == 4 and atlas_checked and helpers_checked:
        if regressions:
            status = "regression"
        else:
            status = ("replicated_signal" if all(orders[k]["gain"] > limit for k in ("aba", "bab", "confirm"))
                      else "inconclusive")
    return dict(status=status, issues=[], metric=metric, section=section, orders=orders,
                noise_floor=limit, attempts=list(records.values()), regressions=regressions, unchecked=unchecked,
                scope="A positive gain favors B. A matched signal is a result for the selected metric and scene. "
                      "Weather, implementation isolation, frame-time impact and visual quality need independent checks.")
