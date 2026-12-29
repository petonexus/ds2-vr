"""Inspect recorded pair delivery without starting or talking to the game."""
from collections import Counter
import math
import re
from statistics import median

import bench_data as data
import pair_rate

PROFILE = ("eye_width", "eye_height", "render_scale_percent", "sharpness_percent", "separation_mm",
           "pair_limit_hz", "display_period_ns")
PAIR_COUNTS = ("pairs", "stereo_unique", "stereo_reused", "flat_or_fading")
OPTIONAL_COUNTS = ("present_gaps", "projection_gaps", "invalid_projection", "interval_errors", "xr_failures", "xr_empty",
                   "heads_guessed", "gpu_retries", "skipped", "pair_wait_us")
SESSION_FIELDS = ("pid", "version", "dll_sha256", "requested_dll_sha256")
SHA = re.compile(r"[0-9a-f]{64}")
MAX_SAMPLE_GAP = 3.0


def integer(x):
    return type(x) is int and x >= 0


def identity(row):
    if (row.get("ok") is not True or row.get("state") != "eyes" or row.get("first_person") is not True
            or row.get("panel") is not False or row.get("frame_generation") is not False
            or row.get("ofxr_clock") is not False):
        return None
    values = tuple(row.get(key) for key in PROFILE)
    width, height, scale, sharpness, separation, limit, period = values
    if (not all(integer(v) for v in (width, height, scale, sharpness, limit, period))
            or not (width and height and scale and period and data.numeric(separation) and separation > 0)):
        return None
    return values


def reference_profile(values):
    return (values is not None and values[:3] == (1536, 1728, 60) and values[3] in pair_rate.SHARPNESS
            and values[5] == 45 and abs(values[6] - 11111111) <= 600)


def deltas(a, b, fields):
    return {k: b[k] - a[k] if integer(a.get(k)) and integer(b.get(k)) else None for k in fields}


def path_activity(states):
    """Summarize the optional native-to-XR observations without changing the cadence verdict."""
    if not any("pair_path" in state for state in states):
        return None
    rows = [state.get("pair_path") for state in states]
    if not all(isinstance(row, dict) for row in rows):
        return dict(counts=None, issue="missing pair path samples")
    generation = rows[0].get("xr_session_generation")
    if (not integer(generation) or not generation
            or any(type(row.get("xr_session_generation")) is not int or row["xr_session_generation"] != generation
                   for row in rows)):
        return dict(counts=None, issue="missing or changed OpenXR session generation")
    stages = ("fresh", "fresh_with_two_eye_calls", "fresh_with_same_epoch_pose", "fresh_with_two_eye_calls_and_pose")
    fields = (*stages, "reused", "failed", "empty", "incompatible", "ring_publications_not_taken",
              "takes_without_stereo_submission_before_replacement")
    if not all(integer(row.get(key)) for row in rows for key in fields):
        return dict(counts=None, issue="missing or invalid pair path counters")
    totals = [rows[0], *(deltas(a, b, fields) for a, b in zip(rows, rows[1:]))]
    for part in totals:
        if any(part[key] < 0 for key in fields):
            return dict(counts=None, issue="pair path counter reset")
        fresh, eyes, pose, both = (part[key] for key in stages)
        if not (max(eyes, pose) <= fresh and max(0, eyes + pose - fresh) <= both <= min(eyes, pose)):
            return dict(counts=None, issue="inconsistent pair path counters")
    return dict(xr_session_generation=generation, counts=deltas(rows[0], rows[-1], fields),
                scope="Camera-age estimate at Present; native CPU calls and OpenXR submission status.")


def check_identity(states):
    """Reject changes or partial records for any identity markers supplied by the source."""
    for key in SESSION_FIELDS:
        if not any(key in row for row in states):
            continue
        first = states[0].get(key)
        valid = (integer(first) and first > 0) if key in ("pid", "version") else bool(
            isinstance(first, str) and SHA.fullmatch(first))
        if not valid or any(type(s.get(key)) is not type(first) or s.get(key) != first for s in states[1:]):
            raise ValueError(f"missing or changed measurement identity ({key})")
    if any("sample_tick_ms" in row for row in states):
        ticks = [row.get("sample_tick_ms") for row in states]
        if not all(integer(t) for t in ticks) or any(b < a for a, b in zip(ticks, ticks[1:])):
            raise ValueError("measurement clock reset or missing sample tick")


def interval(a, b, a_profile, b_profile):
    if a_profile is None or b_profile is None:
        return None, "transition"
    if a_profile != b_profile:
        return None, "profile"
    changes = deltas(a, b, PAIR_COUNTS + OPTIONAL_COUNTS)
    if any(changes[k] is None for k in PAIR_COUNTS):
        return None, "missing counters"
    if any(v is not None and v < 0 for v in changes.values()):
        return None, "counter reset"
    if changes["flat_or_fading"]:
        return None, "transition"
    return changes, None


def headset_key(row):
    build = row.get("requested_dll_sha256")
    version = row.get("version")
    checkout = row.get("checkout")
    profile = identity(row)
    if profile is None or not (integer(version) and isinstance(build, str) and SHA.fullmatch(build)):
        return None
    return (*profile, build, version, checkout if isinstance(checkout, str) else None)


def sum_known(samples, field):
    values = [s[field] for s in samples]
    return sum(values) if None not in values else None


def observed_memory(states):
    cards = [row.get("card") for row in states]
    memory = [card.get("used_mb") if isinstance(card, dict) else None for card in cards]
    return max(memory) if memory and all(data.numeric(mb) and mb > 0 for mb in memory) else None


def pose_age(states):
    if not all(isinstance(row.get("display_pulses"), dict) for row in states):
        return None
    histograms = [row["display_pulses"].get("new_age") for row in states]
    if not all(isinstance(h, list) and len(h) == 8 and all(integer(v) for v in h) for h in histograms):
        return None
    if any(y < x for a, b in zip(histograms, histograms[1:]) for x, y in zip(a, b)):
        return None
    counts = [b - a for a, b in zip(histograms[0], histograms[-1])]
    limit = math.ceil(.95 * sum(counts))
    for bin, count in enumerate(counts):
        limit -= count
        if count and limit <= 0:
            return bin
    return None


def camera_metrics(frames):
    if not all(b[0] == a[0] + 1 and b[1] > a[1] for a, b in zip(frames, frames[1:])):
        return {}
    durations = sorted(b[1] - a[1] for a, b in zip(frames, frames[1:]))
    return (dict(camera_p95_ms=durations[math.ceil(len(durations) * .95) - 1], camera_max_ms=durations[-1])
            if durations else {})


def headset_group(key, samples, include_samples):
    seconds = math.fsum(s["seconds"] for s in samples)
    card = [s["gpu_busy_percent"] for s in samples if s["gpu_busy_percent"] is not None]
    memory = [s["vram_mb"] for s in samples if s["vram_mb"] is not None]
    counts = {k: sum_known(samples, k) for k in OPTIONAL_COUNTS}
    return dict(profile=dict(zip(PROFILE, key[:len(PROFILE)])), requested_dll_sha256=key[-3],
                version=key[-2], checkout=key[-1], windows=len(samples), seconds=seconds,
                new=sum(s["stereo_unique"] for s in samples), reused=sum(s["stereo_reused"] for s in samples),
                produced=sum(s["pairs"] for s in samples), fresh_hz=sum(s["stereo_unique"] for s in samples)/seconds,
                p10_window_hz=sorted(s["fresh_hz"] for s in samples)[math.ceil(len(samples)/10) - 1],
                windows_below_40=sum(s["fresh_hz"] < 40 for s in samples), gpu_median_percent=median(card) if card else None,
                vram_peak_mb=max(memory) if memory else None, vram_samples=len(memory),
                **counts, **({"samples": samples} if include_samples else {}))


def headset(lab, run, start=None, end=None, include_samples=False):
    """Aggregate actual new IDs across adjacent samples with the same observed profile."""
    if any(not data.numeric(v) or v < 0 for v in (start, end) if v is not None) or (
            start is not None and end is not None and end <= start):
        raise ValueError("need a nonnegative and increasing time window")
    groups, excluded = {}, Counter()
    previous, epoch = None, None
    for entry in data.telemetry(lab, run):
        if entry is None:
            previous = None
            excluded["invalid line"] += 1
            continue
        _, row = entry
        if epoch is None:
            epoch = row["at"]
        t = row["at"] - epoch
        key = headset_key(row)
        prior, previous = previous, (t, key, row)
        if prior is None:
            continue
        before, previous_key, a = prior
        seconds = row["at"] - a["at"]
        if (start is not None and before < start) or (end is not None and t > end):
            excluded["outside range"] += 1
            continue
        if not 0 < seconds <= MAX_SAMPLE_GAP:
            excluded["gap"] += 1
            continue
        if previous_key != key and previous_key is not None and key is not None:
            excluded["profile"] += 1
            continue
        counts, reason = interval(a, row, previous_key, key)
        if reason:
            excluded[reason] += 1
            continue
        card = row.get("card") if isinstance(row.get("card"), dict) else {}
        busy, memory = card.get("busy_percent"), card.get("used_mb")
        groups.setdefault(key, []).append(dict(start_s=before, end_s=t, seconds=seconds,
                                               fresh_hz=counts["stereo_unique"]/seconds,
                                               gpu_busy_percent=busy if data.numeric(busy) and 0 <= busy <= 100 else None,
                                               vram_mb=memory if data.numeric(memory) and memory >= 0 else None,
                                               **counts))
    return dict(run=run, excluded=dict(excluded),
                groups=[headset_group(k, v, include_samples) for k, v in groups.items()],
                scope="Adjacent first-person stereo samples without frame generation. Rates count unique IDs by elapsed "
                      "time. Gaps use CPU Present and predicted OpenXR display clocks. This is descriptive telemetry.")


def validate_samples(times, states, frames, offsets):
    if (not all(isinstance(x, list) for x in (times, states, frames, offsets))
            or not all(data.numeric(t) for t in times)
            or not all(isinstance(s, dict) and data.numeric(s.get("sim_yaw"))
                       and all(integer(s.get(k)) for k in pair_rate.COUNTERS) for s in states)
            or not all(isinstance(f, list) and len(f) >= 2 and integer(f[0])
                       and data.numeric(f[1]) for f in frames)
            or not all(integer(i) and i <= len(frames) for i in offsets)):
        raise ValueError("malformed cadence samples")


def cadence_windows(times, states):
    for a, b, t, u in zip(states, states[1:], times, times[1:]):
        counts = deltas(a, b, PAIR_COUNTS)
        issue = None
        if any(v is None or v < 0 for v in counts.values()):
            issue = "invalid pair counters"
        elif counts["flat_or_fading"]:
            issue = "mode"
        elif counts["stereo_unique"] < 45 * (u - t) - 1.5:
            issue = "window"
        yield dict(start_s=t - times[0], seconds=u - t, issue=issue,
                   produced=counts["pairs"], new=counts["stereo_unique"], reused=counts["stereo_reused"],
                   **deltas(a, b, ("present_gaps", "projection_gaps")))


def check_unique_windows(times, states, windows):
    """Submission totals can be correct while individual windows lose fresh IDs."""
    issues = {w["issue"] for w in windows if w["issue"] is not None}
    unique = deltas(states[0], states[-1], ("stereo_unique",))["stereo_unique"]
    if unique is not None and abs(unique - 45 * (times[-1] - times[0])) > 2:
        issues.add("fresh")
    for start, end in [(0, len(states) - 1), *((i, i + 60) for i in range(0, len(states) - 1, 60))]:
        counts = deltas(states[start], states[end], PAIR_COUNTS + ("frames", "frames_repeated"))
        if any(v is None or v < 0 for v in counts.values()):
            issues.add("invalid pair counters")
            continue
        if counts["flat_or_fading"]:
            continue
        if (abs(counts["stereo_reused"] - counts["frames_repeated"]) > 2
                or abs(counts["stereo_unique"] + counts["stereo_reused"] - counts["frames"]) > 2
                or counts["stereo_unique"] - counts["pairs"] > 2):
            issues.add("submission accounting")
        if abs(counts["stereo_unique"] - 45 * (times[end] - times[start])) > 2:
            issues.add("fresh")
    return issues


CADENCE_RING_COUNTS = ("pairs", "pictures", "stereo_unique", "present_gaps", "projection_gaps", "pairs_after_wait",
                       "flat_or_fading", "invalid_projection", "skipped")
CADENCE_ROUTE_COUNTS = ("takes", "fresh", "ring_publications_not_taken", "takes_without_stereo_submission_before_replacement",
                        "incompatible", "failed", "empty", "flat_or_fading")


def submitted_publication(row):
    item = row.get("pair_path", {}).get("latest") or {}
    publication = item.get("publication")
    if (item.get("outcome") != "stereo" or item.get("delivery") not in ("fresh", "reused")
            or not integer(publication) or not publication or item.get("submission_publication") != publication
            or not integer(item.get("id")) or not item["id"] or item.get("submission_ring_id") != item["id"]
            or not integer(row.get("pictures")) or row["pictures"] < publication):
        return None
    return publication


def publication_balance(a, b):
    """The endpoints must name successful stereo submissions with no pending Take."""
    lo, hi = submitted_publication(a), submitted_publication(b)
    if lo is None or hi is None or lo > hi:
        return dict(issue="unmatched stereo endpoints")
    counts = deltas(a, b, CADENCE_RING_COUNTS)
    route = deltas(a["pair_path"], b["pair_path"], CADENCE_ROUTE_COUNTS)
    if any(n is None or n < 0 for n in (*counts.values(), *route.values())):
        return dict(issue="missing or reset publication counters")
    if (counts["pairs"] != counts["pictures"] or counts["flat_or_fading"] or counts["invalid_projection"] or
            any(route[k] for k in ("flat_or_fading", "incompatible", "failed", "empty"))):
        return dict(issue="mixed or failed display interval")
    before, after = a["pictures"] - lo, b["pictures"] - hi
    untaken = route["ring_publications_not_taken"]
    replaced = route["takes_without_stereo_submission_before_replacement"]
    if (hi - lo != route["takes"] + untaken or
            route["takes"] != route["fresh"] + replaced or route["fresh"] != counts["stereo_unique"] or
            counts["pairs_after_wait"] > route["fresh"]):
        return dict(issue="presentation and selection counters do not reconcile")
    return dict(published=counts["pictures"], submitted_fresh=route["fresh"], not_taken=untaken,
                replaced_before_submit=replaced, boundary_before=before, boundary_after=after,
                net_publication_excess=counts["pictures"] - route["fresh"],
                present_gaps=counts["present_gaps"], projection_gaps=counts["projection_gaps"],
                skipped_copies=counts["skipped"], after_wait=counts["pairs_after_wait"])


def publication_accounting(states, times, include_windows):
    evidence = path_activity(states)
    if evidence is None:
        return None
    if evidence["counts"] is None:
        return dict(issue=evidence["issue"])
    if any(n is None or n < 0 for a, b in zip(states, states[1:]) for n in deltas(a, b, CADENCE_RING_COUNTS).values()):
        return dict(issue="missing or reset publication counters")
    total = publication_balance(states[0], states[-1])
    if "issue" in total:
        return total
    if include_windows:
        windows = []
        for i, (a, b) in enumerate(zip(states, states[1:])):
            row = publication_balance(a, b)
            if any(row.get(k) for k in ("not_taken", "replaced_before_submit", "present_gaps", "projection_gaps", "issue")):
                windows.append(dict(second=i+1, seconds=times[i+1] - times[i], **row))
        total["windows"] = windows
    first, last = ((row.get("display_pulses") or {}).get("new_every") for row in (states[0], states[-1]))
    if isinstance(first, list) and isinstance(last, list) and len(first) == len(last) == 8 and all(
            integer(a) and integer(b) and b >= a for a, b in zip(first, last)):
        total["projection_spacing_bins"] = [b - a for a, b in zip(first, last)]
    total["scope"] = "Sampled publication accounting. Per-stage GPU and consumer timing require per-picture traces."
    return total


def read_cadence(path, trial, include_windows=False):
    raw = data.read(path.parent / ("continuous.json" if trial == "sustained" else "motion.json"))
    times, states, frames, offsets = (raw[k] for k in ("times", "states", "frames", "offsets"))
    minutes = 3 if trial == "sustained" else 1
    if len(times) != minutes * 60 + 1:
        raise ValueError("wrong cadence capture duration")
    sources = raw.get("measurement_sources")
    if sources is not None and (not isinstance(sources, dict) or set(sources) != set(pair_rate.MEASUREMENT_HELPERS)
                                or any(not isinstance(h, str) or not SHA.fullmatch(h) for h in sources.values())):
        raise ValueError("invalid cadence measurement source hashes")
    validate_samples(times, states, frames, offsets)
    check_identity(states)
    rows, boundaries = pair_rate.assess_minutes(times, states, frames, offsets)
    total = pair_rate.summary(rows, times[-1] - times[0])
    windows = list(cadence_windows(times, states))
    issues = sorted(set(total["issues"]) | {i for r in rows + boundaries for i in r["issues"]}
                    | check_unique_windows(times, states, windows))
    start, end = raw.get("pulse"), raw.get("exit_pulse")
    audit = pair_rate.integrity(times, states, rows, boundaries, total["issues"], start, end, expected_minutes=minutes)
    profile = identity(states[0])
    if profile is None or any(identity(s) != profile for s in states[1:]):
        issues.append("profile changed or unavailable")
    elif abs(profile[-1] - 11111111) > 600:
        issues.append("display clock is not 90 Hz")
    if not all(isinstance(p, dict) and p.get("dlss") is True for p in (start, end)):
        issues.append("DLSS unavailable or disabled")
    counts, reason = interval(states[0], states[-1], profile, identity(states[-1]))
    if reason:
        issues.append(reason)
    if not any(k in issues for k in ("profile changed or unavailable", "DLSS unavailable or disabled")):
        reference = reference_profile(profile) and pair_rate.reference_renderer(start) and pair_rate.reference_renderer(end)
    else:
        reference = False
    return dict(seconds=times[-1] - times[0], control_profile=profile, reference_renderer=reference,
                measurement_sources=sources,
                pair_path=path_activity(states),
                publication_accounting=publication_accounting(states, times, include_windows),
                counts=counts, source=dict(accepted=not issues, issues=issues, minutes=rows,
                                          boundaries=boundaries, total=total),
                delivery=audit,
                secondary=dict(vram_peak_mb=observed_memory(states), pose_age_p95_pulses=pose_age(states),
                               **camera_metrics(frames)),
                **({"windows": windows} if include_windows else {}))


def replay(lab, key, include_windows=False):
    path = data.evidence(lab, key)
    record = data.record(path)
    if record["trial"] not in ("cadence", "paircadence", "sustained"):
        raise ValueError("expected a cadence, paircadence or sustained trial")
    try:
        result = read_cadence(path, record["trial"], include_windows)
    except (AttributeError, IndexError, KeyError, TypeError, ZeroDivisionError) as exc:
        raise ValueError("malformed cadence evidence") from exc
    return dict(id=key, recorded_outcome=record["outcome"], **result)
