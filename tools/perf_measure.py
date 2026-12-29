"""Capture and score CPU and stereo timing without taking a picture."""
import hashlib
import json
import math
from pathlib import Path
import time

from bench_pairs import deltas, integer, path_activity, pose_age
from clarity_measure import INPUTS, SIZE, projection_profile

SCALE_ORDER = (60, 60, 65, 60, 70, 60)
WINDOW_SECONDS = 6
SOURCES = ("perf_measure.py", "bench_pairs.py", "clarity_measure.py", "stage.py")
FAILURES = ("flat_or_fading", "invalid_projection", "interval_errors", "xr_failures", "xr_empty",
            "heads_guessed", "gpu_retries", "skipped")
COUNTERS = ("pairs", "stereo_unique", "stereo_reused", "present_gaps", "projection_gaps",
            "pair_wait_us", "measured_pairs", "present_to_copy_us", *FAILURES)
STILL = ("still", "aimed", "firing")


def qpc_ms():
    return time.perf_counter_ns() / 1e6


def finite(value):
    return type(value) in (int, float) and math.isfinite(value)


def profile(stage, percent):
    return stage.until(f"the effective {percent}% DLSS geometry and 65% pixel-matched copy",
                       lambda: projection_profile(stage.ask("vr", "status"), percent), 10)


def fit(stage, key, value):
    reply = stage.ask("panel", "set", key, str(value))
    stage.expect(reply.get("ok") is True and reply.get("fit", {}).get(key) == value, f"set {key} to {value}")


def live_version(stage):
    status = stage.ask("status")
    if not status.get("running") or status.get("faults") or status.get("version") != stage.version:
        stage.broken("the trial DLL stopped or its version changed")
    return stage.version


def poll(stage):
    before = qpc_ms()
    vr = stage.ask("vr", "status")
    after = qpc_ms()
    sim = stage.state()
    return dict(before_ms=before, after_ms=after, vr=vr, yaw=sim["head"]["ypr"][0])


def path_rows(stage):
    reply = stage.ask("path")
    end = reply["count"]
    rows = []
    while len(rows) < end:
        batch = stage.ask("path", str(len(rows))).get("frames", [])
        if not batch or batch[0][0] != len(rows) + 1:
            break  # leave the omitted range visible to the offline verifier
        rows.extend(r for r in batch if r[0] <= end)
    return dict(count=end, rows=rows)


def pulse_shot(stage):
    # A controlled load against a known save. Leave every trigger released between pulls.
    stage.sim("trigger r 1")
    try:
        stage.pause(.18)
    finally:
        stage.sim("trigger r 0")


def renderer_profile(pulse, scale, geometry=None):
    if not isinstance(pulse, dict) or pulse.get("dlss") is not True:
        return False
    renderer, output = pulse.get("renderer"), pulse.get("output")
    if not isinstance(renderer, dict) or not isinstance(output, dict):
        return False
    size, (width, height) = geometry or (SIZE, INPUTS[scale])
    full_width, full_height = 2 * size[0], size[1]
    part, requested = renderer.get("scale"), output.get("requested")
    return (renderer.get("aa") == 8 and renderer.get("dynamic") is False and
            finite(part) and finite(requested) and abs(part - requested) < .0001
            and 2 * width - 8 < full_width * part <= 2 * width + .01 and height - 8 < full_height * part <= height + .01
            and output.get("count") == 2 and output.get("sizes") == [full_width, full_height] * 2
            and output.get("first") == pulse.get("viewport") == [0, 0, 2 * width, height]
            and output.get("second") == [0, 0, width, height])


def collect(stage, phase, scale, block):
    version = live_version(stage)
    start_pulse = stage.ask("view", "pair").get("pulse")
    hooks_before = stage.ask("time")
    gun_before = stage.ask("gun") if phase in ("aimed", "firing") else None
    before = stage.ask("path", "start")
    stage.expect(before.get("ok") is True, "the camera trace started")
    try:
        start = stage.clock()
        samples = [poll(stage)]
        for step in range(1, WINDOW_SECONDS + 1):
            if phase == "firing" and step in (1, 3, 5):
                pulse_shot(stage)
            stage.pause(max(0, start + step - stage.clock()))
            samples.append(poll(stage))
    finally:
        stage.ask("path", "stop")
    gun_after = stage.ask("gun") if gun_before is not None else None
    hooks_after = stage.ask("time")
    end_pulse = stage.ask("view", "pair").get("pulse")
    return dict(block=block, scale=scale, phase=phase, version=version, end_version=live_version(stage),
                pulse=[start_pulse, end_pulse],
                samples=samples, camera=path_rows(stage), hooks=[hooks_before, hooks_after], gun=[gun_before, gun_after])


def capture_window(stage, phase, scale, block):
    if phase != "turn":
        return collect(stage, phase, scale, block)
    stage.sim("head orbit 60 12000")
    orbit = stage.clock()
    try:
        stage.pause(1)
        return collect(stage, phase, scale, block)
    finally:
        # Changing the head pose does not cancel an active orbit.
        stage.pause(max(0, 13 - (stage.clock() - orbit)))
        stage.head()


def phase_clock(record):
    samples = record["samples"]
    if len(samples) != WINDOW_SECONDS + 1:
        raise ValueError("missing phase polls")
    brackets = [(row["before_ms"], row["after_ms"]) for row in samples]
    if any(not finite(a) or not finite(b) or not 0 <= b - a <= 100 for a, b in brackets):
        raise ValueError("invalid or stalled status poll")
    times = [(a + b) / 2 for a, b in brackets]
    if (any(b[0] < a[1] for a, b in zip(brackets, brackets[1:]))
            or any(not 850 <= b - a <= 1150 for a, b in zip(times, times[1:]))
            or abs(times[-1] - times[0] - WINDOW_SECONDS * 1000) > 150):
        raise ValueError("phase poll timing changed")
    return times, brackets[0][1], brackets[-1][0]


def checked_counts(samples, fields):
    if any(not integer(row.get(k)) for row in samples for k in fields):
        raise ValueError("missing counters")
    if any(b[k] < a[k] for a, b in zip(samples, samples[1:]) for k in fields):
        raise ValueError("counter reset within the phase")
    return deltas(samples[0], samples[-1], fields)


def camera_summary(path, begin, end):
    rows = path["rows"]
    if not rows or len(rows) != path["count"] or any(
            len(row) < 11 or row[0] != index or not all(map(finite, row[1:11])) for index, row in enumerate(rows, 1)):
        raise ValueError("camera rows missing or overwritten")
    if any(a[1] >= b[1] for a, b in zip(rows, rows[1:])):
        raise ValueError("camera clock reset")
    selected = [r for r in rows if begin <= r[1] <= end]
    if len(selected) < 2 or selected[0][1] - begin > 100 or end - selected[-1][1] > 100:
        raise ValueError("camera evidence does not cover this QPC window")
    gaps = sorted(b[1] - a[1] for a, b in zip(selected, selected[1:]))
    return dict(count=len(selected), p95_ms=gaps[math.ceil(.95 * len(gaps)) - 1], max_ms=gaps[-1],
                start=selected[0][2:5], forward=selected[0][5:8],
                axis_drift=max(math.dist(r[5:11], selected[0][5:11]) for r in selected),
                travel_m=max(math.dist(r[2:5], selected[0][2:5]) for r in selected))


def hooks_delta(readings, fresh):
    a, b = (sample.get("hooks") or {} for sample in readings)
    if not fresh or not a or set(a) != set(b):
        return None
    result = {}
    for name in a:
        x, y = a[name], b[name]
        if (not integer(x.get("calls")) or not integer(y.get("calls")) or y["calls"] < x["calls"]
                or not finite(x.get("us")) or not finite(y.get("us")) or y["us"] < x["us"]):
            return None
        calls = y["calls"] - x["calls"]
        work = y["us"] - x["us"]
        result[name] = dict(calls=calls, ms_per_fresh=work / (1000 * fresh), us_per_call=work / calls if calls else None)
    return result


def score(record, geometry=None):
    samples = record["samples"]
    times, begin, end = phase_clock(record)
    if not integer(record["version"]) or not record["version"] or record["end_version"] != record["version"]:
        raise ValueError("module identity changed")
    if len(record["pulse"]) != 2 or not all(renderer_profile(p, record["scale"], geometry) for p in record["pulse"]):
        raise ValueError("missing or incompatible renderer atlas at the phase boundaries")
    states = [s["vr"] for s in samples]
    signatures, pictures, ticks = [], [], []
    for row, vr in zip(samples, states):
        signature = projection_profile(vr, record["scale"], geometry)
        if (signature is None or vr.get("ok") is not True or vr.get("pair_limit_hz") != 45 or
                not integer(vr.get("display_period_ns")) or abs(vr["display_period_ns"] - 11111111) > 600):
            raise ValueError("unverified render, copy or 45/90 profile")
        tick = vr.get("pair_path_qpc_hz")
        last = vr["pair_path"]["latest"]
        if not integer(tick) or not tick or not integer(last.get("end_frame_return_qpc")):
            raise ValueError("missing calibrated projection clock")
        if (not integer(last.get("id")) or not last["id"] or last["id"] != last.get("submission_ring_id") or
                last["publication"] != last.get("submission_publication") or not integer(last.get("present_qpc"))):
            raise ValueError("publication and submission disagree")
        projected = 1000 * last["end_frame_return_qpc"] / tick
        if not row["before_ms"] - 250 <= projected <= row["after_ms"]:
            raise ValueError("stale projection or incompatible QPC origin")
        signatures.append(tuple(signature[key] for key in ("lease", "epoch", "transfer", "format", "ipd", "detail")) + (tick,))
        pictures.append((last["publication"], last["id"], last["present_qpc"], signature["stamp"][2], projected))
        ticks.append(vr["sample_tick_ms"])
    if len(set(signatures)) != 1:
        raise ValueError("pose, format, separation or clock changed")
    if any(abs((b - a) - (end_ms - start_ms)) > 125 for a, b, start_ms, end_ms in zip(ticks, ticks[1:], times, times[1:])):
        raise ValueError("status clock disagreed with the polling clock")
    for a, b in zip(pictures, pictures[1:]):
        if any(y < x for x, y in zip(a, b)) or (b[3] > a[3] and not all(b[i] > a[i] for i in range(3))):
            raise ValueError("publication clock or identity did not advance with fresh pairs")
    path = path_activity(states)
    if path is None or path["counts"] is None:
        raise ValueError("unverified or reset pair path")
    counts = checked_counts(states, COUNTERS)
    yaw = [s["yaw"] for s in samples]
    if not all(map(finite, yaw)):
        raise ValueError("missing head trajectory")
    steps = [math.remainder(b - a, 360) for a, b in zip(yaw, yaw[1:])]
    if record["phase"] == "turn":
        moving = all(40 <= d <= 80 for d in steps) or all(-80 <= d <= -40 for d in steps)
    else:
        moving = record["phase"] in STILL and sum(map(abs, steps)) <= 2
    if not moving:
        raise ValueError("unexpected head trajectory")
    if record["phase"] in ("aimed", "firing"):
        gun_a, gun_b = record["gun"]
        wanted = 3 if record["phase"] == "firing" else 0
        if not all(isinstance(g, dict) and g.get("ok") is True and integer(g.get("shots")) and integer(g.get("own"))
                   and isinstance(g.get("gun"), dict) and g["gun"].get("id") for g in (gun_a, gun_b)):
            raise ValueError("missing weapon identity or shot counters")
        if (gun_b["shots"] - gun_a["shots"] != wanted or gun_b["own"] - gun_a["own"] != wanted or
                gun_a["gun"]["id"] != gun_b["gun"]["id"] or gun_a["gun"].get("kind") != gun_b["gun"].get("kind")):
            raise ValueError("firing work differs from the scheduled pulls")
    camera = camera_summary(record["camera"], begin, end)
    fresh, elapsed = path["counts"]["fresh"], (times[-1] - times[0]) / 1000
    rejects = [k for k in FAILURES if counts[k]]
    if abs(counts["stereo_unique"] - fresh) > 2 or path["counts"]["incompatible"]:
        rejects.append("submission identity")
    motion_ok = record["phase"] in ("turn", "firing") or (camera["travel_m"] <= .03 and camera["axis_drift"] <= .005)
    if not motion_ok:
        rejects.append("stationary camera moved")
    short = sum(b[3] - a[3] < .045 * (end_ms - start_ms) - 1.5
                for a, b, start_ms, end_ms in zip(pictures, pictures[1:], times, times[1:]))
    costs = hooks_delta(record["hooks"], fresh)
    if costs is None:
        rejects.append("CPU hook evidence unavailable")
    gate = (not rejects and not short and abs(fresh - 45 * elapsed) <= 2 and not counts["present_gaps"] and
            not counts["projection_gaps"] and camera["max_ms"] <= 33.33)
    return dict(fresh_hz=fresh / elapsed, repeat_hz=path["counts"]["reused"] / elapsed, seconds=elapsed,
                cadence_screen=gate, issues=rejects, counts=counts, pair_path=path, camera=camera,
                copy_profile=dict(zip(("lease", "epoch", "transfer", "format", "ipd", "detail", "qpc_hz"), signatures[0])),
                pose_age_p95_pulses=pose_age(states), hook_cpu=costs, short_windows=short,
                present_to_copy_us=counts["present_to_copy_us"] / counts["measured_pairs"] if counts["measured_pairs"] else None,
                gpu_qpc_window_ms=[begin, end])


def run(stage, combat=False):
    if stage.context.get("scene") != "slope-2":
        stage.broken("use the slope-2 proof save on foot")
    if time.get_clock_info("perf_counter").implementation != "QueryPerformanceCounter()":
        stage.broken("this timing trial requires Windows QPC")
    old = stage.ask("panel")["fit"]
    scale_key, sharp_key = "render_scale_percent", "sharpness_percent"
    sources = {name: hashlib.sha256(Path(__file__).with_name(name).read_bytes()).hexdigest() for name in SOURCES}
    artifact = dict(schema=1, pid=stage.pid, measurement_sources=sources, sections=[])
    issues = []
    try:
        fit(stage, sharp_key, 65)
        for block, scale in enumerate((60,) if combat else SCALE_ORDER):
            fit(stage, scale_key, scale)
            stage.head()
            if combat:
                if not stage.weapon(True):
                    stage.unknown("draw a firearm with three usable rounds")
                stage.hands(right=(0.1, 1.4, -0.4, 0, 90, 0))
                stage.sim("trigger l 1")
            profile(stage, scale)
            stage.pause(2)
            for phase in ("aimed", "firing") if combat else ("still", "turn"):
                section = capture_window(stage, phase, scale, block)
                artifact["sections"].append(section)
                try:
                    section["score"] = score(section)
                except ValueError as exc:
                    section["issue"] = str(exc)
                    issues.append(f"{block}/{phase}: {exc}")
    finally:
        try:
            (stage.folder / "performance.json").write_text(json.dumps(artifact, allow_nan=False), encoding="utf-8")
        finally:
            try:
                if combat:
                    try:
                        stage.sim("input clear")
                    finally:
                        stage.weapon(False)
            finally:
                try:
                    fit(stage, scale_key, old[scale_key])
                finally:
                    fit(stage, sharp_key, old[sharp_key])
    stage.note(performance_sections=len(artifact["sections"]), timing_issues=issues)
    if issues:
        stage.unknown("; ".join(issues))
    stage.expect(bool(artifact["sections"]), "the no-capture timing phases have replayable delivery and cost evidence")
