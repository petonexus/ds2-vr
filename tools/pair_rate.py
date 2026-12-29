"""Score a 60 s run with a 45 Hz limit. Reject missing observations and count repeats separately."""
import math

MAX_GAP_MS = 1000 / 30
COUNTERS = ("pairs", "frames", "frames_repeated", "heads_named", "heads_guessed", "skipped", "gpu_retries")
MEASUREMENT_HELPERS = ("pair_measure.py", "pair_rate.py")
SHARPNESS = (0, 50, 65)  # the standard since 25 December 2026, and those of the evidence before it


def assess(times, states, frames):
    if (len(times) != 61 or len(states) != len(times) or not all(map(math.isfinite, times))
            or any(b <= a for a, b in zip(times, times[1:]))):
        raise ValueError("need 61 consecutive, increasing timestamps")
    elapsed = times[-1] - times[0]
    first, last = states[0], states[-1]
    issues = []
    # Screen repeats are separate from stereo repeats. A brief switch can fall entirely between polls.
    stereo = all(s["first_person"] and s["state"] == "eyes" and not s["panel"]
                 and s.get("screens_reused") == first.get("screens_reused")
                 and s.get("flat_or_fading") == first.get("flat_or_fading") for s in states)
    if not stereo or any(not (s["pair_limit_hz"] == 45 and not s["frame_generation"] and not s["ofxr_clock"]
                              and s["eye_width"] == first["eye_width"] and s["eye_height"] == first["eye_height"])
                         for s in states):
        issues.append("mode")
    pairs, submitted, repeated, named, guessed, skipped, retries = (last[k] - first[k] for k in COUNTERS)
    fresh = submitted - repeated
    if guessed or skipped or retries or abs(named - fresh) > 2:
        issues.append("tracking")
    steps = [math.remainder(b["sim_yaw"] - a["sim_yaw"], 360) for a, b in zip(states, states[1:])]
    rotations = abs(sum(steps)) / 360
    if not 9.85 <= rotations <= 10.15 or any(not 40 <= abs(s) <= 80 for s in steps):
        issues.append("orbit")
    slowest = math.inf
    for i, (a, b) in enumerate(zip(states, states[1:])):
        dt = times[i+1] - times[i]
        delivered = b["frames"] - a["frames"] - b["frames_repeated"] + a["frames_repeated"]
        if delivered < 0 or any(b[k] < a[k] for k in COUNTERS):
            issues.append("counters")
            break
        least = min(delivered, b["pairs"] - a["pairs"])
        slowest = min(slowest, least / dt)
        if not .9 <= dt <= 1.1 or least < 45 * dt - 1.5:
            if "window" not in issues:
                issues.append("window")
    # Allow one pair at either end of the window. A shortfall inside it still counts.
    if abs(elapsed - 60) > .1 or abs(pairs - 45 * elapsed) > 2 or abs(fresh - 45 * elapsed) > 2:
        issues.append("fresh")
    gaps = sorted(b[1] - a[1] for a, b in zip(frames, frames[1:]))
    if (abs(len(frames) - pairs) > 5 or not gaps or any(b[0] != a[0] + 1 for a, b in zip(frames, frames[1:]))
            or any(not math.isfinite(g) or g <= 0 for g in gaps)):
        issues.append("path")
    p95 = gaps[math.ceil(.95 * len(gaps))-1] if gaps else None
    if gaps and (p95 > 25 or gaps[-1] > MAX_GAP_MS):
        issues.append("gap")
    # The submission counter includes screen frames. Keep the raw samples for diagnosis, with no stereo rate for this minute.
    return dict(sim_turns=round(rotations, 3), pairs=pairs, pairs_per_second=round(pairs / elapsed, 3) if stereo else None,
                fresh=fresh if stereo else None, fresh_hz=round(fresh / elapsed, 3) if stereo else None,
                repeated=repeated, named=named, guessed=guessed, skipped=skipped, gpu_retries=retries,
                pose_ms_p95=p95 if stereo else None, max_gap_ms=gaps[-1] if stereo and gaps else None,
                min_hz=round(slowest, 3) if stereo and math.isfinite(slowest) else None,
                eye=[first["eye_width"], first["eye_height"]]), issues


def summary(minutes, elapsed):
    """Use a single start and end allowance across the whole run, even if each minute passed."""
    if not minutes or not math.isfinite(elapsed) or elapsed <= 0:
        raise ValueError("need at least one measured minute")
    if any(m["fresh"] is None for m in minutes):
        return dict(issues=["mode"], fresh=None, fresh_hz=None)
    pairs = sum(m["pairs"] for m in minutes)
    fresh = sum(m["fresh"] for m in minutes)
    short = any(abs(n - 45 * elapsed) > 2 for n in (pairs, fresh))
    return dict(issues=["fresh"] if short else [], fresh=fresh, fresh_hz=round(fresh / elapsed, 3))


def assess_minutes(times, states, frames, offsets):
    """Score each minute and the camera frames straddling its boundaries."""
    if (len(offsets) < 2 or len(times) != 60 * (len(offsets) - 1) + 1 or len(states) != len(times)
            or offsets[0] != 0 or offsets[-1] != len(frames) or any(a > b for a, b in zip(offsets, offsets[1:]))):
        raise ValueError("need whole minutes with consecutive frame ranges")
    minutes, boundaries = [], []
    for i, (start, stop) in enumerate(zip(offsets, offsets[1:])):
        samples = slice(60 * i, 60 * (i + 1) + 1)
        row, issues = assess(times[samples], states[samples], frames[start:stop])
        minutes.append(dict(minute=i + 1, issues=issues, **row))
        if i:
            issues = []
            gap = None
            if start == offsets[i - 1] or start == stop:
                issues.append("path")
            else:
                before, after = frames[start - 1:start + 1]
                measured = after[1] - before[1]
                if after[0] != before[0] + 1 or not math.isfinite(measured) or measured <= 0:
                    issues.append("path")
                else:
                    gap = measured
                    if gap > MAX_GAP_MS:
                        issues.append("gap")
            boundaries.append(dict(after_minute=i, gap_ms=gap, issues=issues))
    return minutes, boundaries


def delivery(times, states, minute):
    """Independent no-reuse audit for a previously scored minute. Expose missing legacy evidence."""
    issues = list(minute["issues"])
    result = dict(issues=issues)
    if minute["max_gap_ms"] is not None and minute["max_gap_ms"] > 33.33:
        issues.append("camera gap")
    if minute["repeated"]:
        issues.append("repeated")
    separation = states[0].get("separation_mm")
    if any(s.get("render_scale_percent") != 60 or s.get("sharpness_percent") not in SHARPNESS or
           (s["eye_width"], s["eye_height"]) != (1536, 1728) or not separation or separation <= 0 or
           s.get("separation_mm") != separation or abs((s.get("display_period_ns") or 0) - 11111111) > 600 for s in states):
        issues.append("profile")

    def changes(samples, keys, label):
        if any(any(type(s.get(k)) is not int or s[k] < 0 for k in keys) for s in samples):
            issues.append("missing " + label)
            return {}
        if any(any(b[k] < a[k] for k in keys) for a, b in zip(samples, samples[1:])):
            issues.append(label + " reset")
        return {k: samples[-1][k] - samples[0][k] for k in keys}

    failures = ("invalid_projection", "flat_or_fading", "xr_failures", "xr_empty")
    ids = changes(states, ("stereo_unique", "stereo_reused") + failures, "IDs")
    clocks = changes(states, ("pair_intervals", "present_gaps", "projection_gaps", "interval_errors"), "intervals")
    runtime = changes([s.get("simulator") or {} for s in states],
                      ("waitFrames", "beginFrames", "endFrames", "layeredFrames", "framesDiscarded"), "runtime")
    result.update(**ids, **clocks, **runtime)
    if ids:
        fresh = ids["stereo_unique"]
        if ids["stereo_reused"] and "repeated" not in issues:
            issues.append("repeated")
        if (minute["fresh"] is None or abs(fresh - minute["fresh"]) > 2 or
                abs(fresh - 45 * (times[-1] - times[0])) > 2):
            issues.append("ID count")
        short = sum(b["stereo_unique"] - a["stereo_unique"] < 45 * (times[i+1] - times[i]) - 1.5
                    for i, (a, b) in enumerate(zip(states, states[1:])))
        result["short_id_windows"] = short
        if short:
            issues.append("ID window")
        issues.extend(k for k in failures if ids[k])
        if clocks and abs(fresh - clocks["pair_intervals"]) > 2:
            issues.append("interval count")
    if clocks:
        issues.extend(k for k in ("present_gaps", "projection_gaps", "interval_errors") if clocks[k])
    if runtime:
        ended = runtime["endFrames"]
        if (runtime["framesDiscarded"] or ended <= 0 or runtime["layeredFrames"] != ended or
                abs(ended - (states[-1]["frames"] - states[0]["frames"])) > 2 or
                any(abs(runtime[k] - ended) > 1 for k in ("waitFrames", "beginFrames"))):
            issues.append("runtime")
    return result


def reference_renderer(pulse):
    """Check the measured atlas alongside the requested percentages. The two axes align independently."""
    renderer, output = pulse.get("renderer"), pulse.get("output")
    if not isinstance(renderer, dict) or not isinstance(output, dict):
        return False
    scale, requested = renderer.get("scale"), output.get("requested")
    return (renderer.get("aa") == 8 and renderer.get("dynamic") is False and output.get("count") == 2 and
            type(scale) in (float, int) and abs(scale - .60) < .005 and
            type(requested) in (float, int) and abs(scale - requested) < .0001 and
            output.get("sizes") == [3072, 1728, 3072, 1728] and output.get("second") == [0, 0, 920, 1040] and
            output.get("first") == pulse.get("viewport") == [0, 0, 1840, 1040])


def integrity(times, states, minutes, boundaries, run_issues, start_pulse, end_pulse, *, expected_minutes=3):
    """A strict verdict for the requested cadence or sustained duration."""
    issues = list(run_issues)
    measured = [delivery(times[60*i:60*i+61], states[60*i:60*i+61], row) for i, row in enumerate(minutes)]
    if len(minutes) != expected_minutes or len(boundaries) != expected_minutes - 1:
        issues.append("duration")
    for pulse in (start_pulse, end_pulse):
        if not isinstance(pulse, dict) or pulse.get("dlss") is None:
            issue = "DLSS unavailable" if pulse is None or isinstance(pulse, dict) else "renderer"
        elif pulse["dlss"] is not True:
            issue = "DLSS"
        elif not reference_renderer(pulse):
            issue = "renderer"
        else:
            continue
        if issue not in issues:
            issues.append(issue)
    if any(b["issues"] or b["gap_ms"] is None or b["gap_ms"] > 33.33 for b in boundaries):
        issues.append("boundary")
    if all("stereo_unique" in m for m in measured) and measured:
        if abs(sum(m["stereo_unique"] for m in measured) - 45 * (times[-1] - times[0])) > 2:
            issues.append("ID count")
    return dict(accepted=not issues and not any(m["issues"] for m in measured), issues=issues, minutes=measured)
