"""Join armed host-clock observations without converting OpenXR display times to QPC."""
from collections import Counter
from itertools import pairwise
import math
import statistics
from typing import NamedTuple

import bench_data as data


class Picture(NamedTuple):
    id: int
    ordinal: int


class Publication(NamedTuple):
    picture: Picture
    present: int
    before: int
    after: int
    flat: int


class Read(NamedTuple):
    before: int
    after: int
    picture: Picture


class Take(NamedTuple):
    at: int
    picture: Picture


def vector(row, length, signed=False):
    if (not isinstance(row, list) or len(row) != length
            or any(type(x) is not int or (not signed and x < 0) for x in row)):
        raise ValueError("malformed trace row")
    return row


def picture(id_, ordinal):
    if bool(id_) != bool(ordinal):
        raise ValueError("partial picture identity")
    return Picture(id_, ordinal)


def reader(row):
    before, after, id_, ordinal = vector(row, 4)
    found = picture(id_, ordinal)
    if before > after or (not before and (after or found.id)):
        raise ValueError("invalid snapshot clock")
    return Read(before, after, found)


def take(row, read):
    when, id_, ordinal = vector(row, 3)
    got = picture(id_, ordinal)
    if bool(when) != bool(id_) or (when and (not read.before or when < read.after or got != read.picture)):
        raise ValueError("Take does not match its snapshot")
    return Take(when, got)


def publications(rows):
    known = {}
    attempts = 0
    previous_id, previous_present, previous_after = 0, 0, 0
    for row in rows:
        id_, ordinal, present, before, after, flat = vector(row, 6)
        if id_ <= previous_id or flat not in (0, 1) or not present:
            raise ValueError("publication identity regressed")
        previous_id = id_
        if not ordinal:
            if before or after:
                raise ValueError("a failed copy has a publication clock")
            attempts += 1
            continue
        if (not previous_present < present <= before <= after or before < previous_after
                or (known and ordinal != next_ordinal)):
            raise ValueError("publication sequence or clock has holes")
        next_ordinal = ordinal + 1
        previous_present, previous_after = present, after
        known[ordinal] = Publication(Picture(id_, ordinal), present, before, after, flat)
    return known, attempts


def frames(rows, known):
    decisions, takes, observed = [], {}, {}
    last_take = last_read = Picture(0, 0)
    previous_after, previous_display, previous_submitted = 0, 0, 0
    for index, row in enumerate(rows):
        early, late = (reader(row[k]) for k in ("early", "late"))
        initial, latest = (take(row[k], read) for k, read in (("take_early", early), ("take_late", late)))
        start, wake, allowed = vector(row["wait"], 3)
        end_in, end_out = vector(row["end"], 2)
        results = vector(row["xr_results"], 3, signed=True)
        id_, seq, display, epoch, source_epoch, lease, tracked, reused = vector(row["submitted"], 8)
        if (not early.before or early.before < previous_after or allowed not in (0, 1) or (allowed and not wake)
                or tracked not in (0, 1)
                or reused not in (0, 1) or bool(start) != bool(wake) or start > wake or (start and start < early.after)
                or bool(end_in) != bool(end_out) or (end_in and (not wake or not wake <= end_in <= end_out))
                or (late.before and (not allowed or late.before < wake or (end_in and late.after > end_in)))
                or (initial.at and start and initial.at > start) or (latest.at and end_in and latest.at > end_in)):
            raise ValueError("consumer timing brackets are inconsistent")
        reason = row["late_reason"]
        if (allowed != (reason != "not_called") or bool(latest.at) != (reason == "taken") or
                reason not in ("not_called", "guard", "empty", "same", "layer_or_size", "allocator", "bind", "taken")):
            raise ValueError("late selection decision is incomplete")
        previous_after = max(early.after, late.after, latest.at, initial.at, wake, end_out)
        for label, r in (("early", early), (reason, late)):
            if r.before:
                if r.picture.ordinal < last_read.ordinal or (r.picture.ordinal == last_read.ordinal and r.picture != last_read):
                    raise ValueError("newest snapshot regressed on the same ring")
                last_read = r.picture
                if r.picture.ordinal in known:
                    pub = known[r.picture.ordinal]
                    if r.picture != pub.picture or pub.before > r.after:
                        raise ValueError("newest snapshot disagrees with publication")
                observed.setdefault(r.picture.ordinal, []).append(dict(stage=label, read=[r.before, r.after]))
        for got, read in ((initial, early), (latest, late)):
            if got.at:
                if got.picture.ordinal <= last_take.ordinal:
                    raise ValueError("Take identity regressed")
                last_take = got.picture
                takes[got.picture.ordinal] = dict(frame=index + 1, at=got.at, read=[read.before, read.after])
        result = row["result"]
        if result not in ("stereo", "flat", "empty", "failed", "allocator", "suppressed", "unattempted"):
            raise ValueError("unknown frame result")
        if result == "stereo":
            submitted = picture(id_, seq)
            if (not end_out or any(results) or not seq or not display or display <= previous_display or seq < previous_submitted
                    or (last_take.id and submitted != last_take)):
                raise ValueError("successful submission has an incompatible picture or clock")
            decisions.append(dict(index=index, picture=submitted, epoch=epoch, source_epoch=source_epoch, lease=lease,
                                  display=display, early=early,
                                  tracked=bool(tracked), reused=bool(reused), read=late if late.before else early,
                                  late_allowed=bool(allowed), late_reason=reason, wait=(start, wake), end=(end_in, end_out)))
            previous_display, previous_submitted = display, seq
    return decisions, takes, observed


def placement(p, d):
    """Estimate no ordering when a publish and the decision's load might overlap."""
    r = d["read"]
    if p.before > r.after:
        verdict = "arrived_after_selection"
    elif p.after < r.before:
        if r.picture.ordinal < p.picture.ordinal:
            raise ValueError("a completed publication was invisible to a later snapshot")
        verdict = "already_superseded"
    else:
        verdict = "overlaps_selection"
    a, b = d["wait"]
    wait = ("before_wait" if p.after < a else "during_wait" if a < p.before and p.after < b else
            "after_wait" if p.before > b else "overlaps_wait")
    return dict(case=verdict, wait=wait, cutoff=[r.before, r.after], cutoff_picture=r.picture.ordinal, wait_bracket=[a, b],
                late_allowed=d["late_allowed"], late_reason=d["late_reason"], last_displayed=d["picture"].ordinal)


def reload_phase(publication, marks, hz):
    if not marks:
        return None
    names = ("press_start_ms", "press_applied_ms", "reloading_seen_ms", "aim_returned_ms")
    times = [marks.get(k) for k in names]
    if (any(type(t) not in (float, int) or not math.isfinite(t) or t <= 0 for t in times)
            or any(b < a for a, b in zip(times, times[1:]))):
        raise ValueError("invalid reload command clocks")
    command, _, entered, aimed = (t * hz / 1000 for t in times)
    if publication.after < command:
        return "before_press"
    if publication.before > aimed:
        return "after_aim_return"
    if publication.before > entered and publication.after < aimed:
        return "observed_reloading"
    return "reload_boundary_uncertain"


def ms(ticks, hz):
    return round(ticks * 1000 / hz, 6)


def timing_stats(windows):
    return {name: dict(n=len(values), p50=round(statistics.median(values), 6), p95=ordered[math.ceil(.95 * len(values)) - 1],
                       max=ordered[-1])
            for name, values in windows.items() if values and (ordered := sorted(values))}


def timing(known, takes, stereo, lo, hi, hz, reload_marks):
    fresh = [stereo[0], *(b for a, b in pairwise(stereo) if a["picture"] != b["picture"])]
    published = [known[ordinal] for ordinal in range(lo, hi + 1)]
    timings = dict(
        present_interval=[ms(b.present - a.present, hz) for a, b in pairwise(published)],
        present_to_publish=[ms(p.after - p.present, hz) for p in published],
        xr_wait=[ms(d["wait"][1] - d["wait"][0], hz) for d in stereo],
        xr_return_to_end=[ms(d["end"][1] - d["wait"][1], hz) for d in stereo],
        xr_end_call=[ms(d["end"][1] - d["end"][0], hz) for d in stereo],
        end_to_next_early=[ms(b["early"].before - a["end"][1], hz) for a, b in pairwise(stereo)
                           if b["index"] == a["index"] + 1],
    )
    delivery = dict(publish_to_take=[], take_to_end=[], present_to_end=[])
    reloading = {name: [] for name in (*delivery, "present_interval")}
    gaps = Counter(present=0, projection_with_omission=0, projection_without_omission=0)
    for d in fresh:
        ordinal = d["picture"].ordinal
        p, picked, finished = known[ordinal], takes[ordinal]["at"], d["end"][1]
        if picked < p.before or finished < picked:
            raise ValueError("a successful Take lies outside its publication and submission clocks")
        # A Take can finish inside the store bracket. The actual store is known only to precede the Take.
        sample = dict(publish_to_take=ms(picked - min(p.after, picked), hz),
                      take_to_end=ms(finished - picked, hz), present_to_end=ms(finished - p.present, hz))
        for name, duration in sample.items():
            delivery[name].append(duration)
        if reload_phase(p, reload_marks, hz) == "observed_reloading":
            for name, duration in sample.items():
                reloading[name].append(duration)
            if ordinal > lo and reload_phase(known[ordinal - 1], reload_marks, hz) == "observed_reloading":
                reloading["present_interval"].append(ms(p.present - known[ordinal - 1].present, hz))
    displays = []
    for a, b in pairwise(fresh):
        first, last = a["picture"].ordinal, b["picture"].ordinal
        native = known[last].present - known[first].present
        display_ns = b["display"] - a["display"]
        gaps["present"] += native > hz * 3333 // 100000
        if display_ns > 33330000:
            gaps["projection_with_omission" if last > first + 1 else "projection_without_omission"] += 1
        displays.append(display_ns / 1e6)
    timings.update(delivery, fresh_projection_interval=displays)
    return timing_stats(timings), dict(gaps), timing_stats(reloading)


def loss_clocks(pub, next_pub, prev, following, hz):
    wait_in, wait_out = following["wait"]
    return dict(
        publish_after_previous_selection_ms=[ms(pub.before - prev["read"].after, hz),
                                             ms(pub.after - prev["read"].before, hz)],
        publish_after_previous_end_ms=[ms(t - prev["end"][1], hz) for t in (pub.before, pub.after)],
        ring_visibility_ms=[ms(next_pub.before - pub.after, hz), ms(next_pub.after - pub.before, hz)],
        superseded_during_successor_wait=(following["index"] == prev["index"] + 1
                                          and wait_in < pub.before <= pub.after <= next_pub.before
                                          and next_pub.after < wait_out),
    )


def analyze(window):
    meta = window["meta"]
    hz = meta["qpc_hz"]
    if (type(hz) is not int or hz <= 0 or not meta.get("ok")
            or any(meta.get(k) is not False for k in ("lost", "overflow", "invalidated"))
            or meta["publications"] != len(window["publications"]) or meta["frames"] != len(window["frames"])):
        raise ValueError("capture has missing rows or crossed a recorder lifetime")
    profile_start, profile_end = (window.get(key) for key in ("profile_start", "profile_end"))
    if "profile_start" in window and (not profile_start or not profile_end or profile_start != profile_end or
                                      profile_start.get("qpc_hz") != hz):
        raise ValueError("effective stereo profile or QPC changed in the capture")
    known, failed_copies = publications(window["publications"])
    submissions, takes, observed = frames(window["frames"], known)
    anchors = [d for d in submissions if d["picture"].ordinal in known and d["picture"].ordinal in takes]
    if len(anchors) < 2 or anchors[0]["picture"].ordinal == anchors[-1]["picture"].ordinal:
        raise ValueError("need two complete stereo anchors")
    start, end = anchors[0], anchors[-1]
    lo, hi = start["picture"].ordinal, end["picture"].ordinal
    if profile_start and (profile_start["epoch"], profile_start["lease"]) != (start["epoch"], start["lease"]):
        raise ValueError("joined pictures crossed the stereo profile's epoch or pose lease")
    # Include only a single actual view epoch with its known source lease. Never bridge a reload or tracking gap.
    interior = [d for d in submissions if start["index"] <= d["index"] <= end["index"]]
    if any(not d["tracked"] or not d["lease"] or d["lease"] != start["lease"] or
           d["epoch"] != start["epoch"] or d["source_epoch"] != d["epoch"] for d in interior):
        raise ValueError("tracking epoch or pose lease changed in the measured interval")
    if any(row["result"] == "flat" for row in window["frames"][start["index"]:end["index"] + 1]):
        raise ValueError("a screen transition interrupts the stereo interval")
    if hi - lo + 1 > len(known) or any(p not in known or known[p].flat for p in range(lo, hi + 1)):
        raise ValueError("publication coverage is incomplete or includes a flat picture")
    collect_ms = None
    if window["name"] == "cadence":
        marks = window.get("markers") or {}
        collect_ms, stop_ms = (marks.get(key) for key in ("collect_start_ms", "collect_end_ms"))
        if (any(type(t) not in (float, int) or not math.isfinite(t) or t <= 0 for t in (collect_ms, stop_ms))
                or not collect_ms < stop_ms
                or collect_ms * hz / 1000 >= end["end"][1] or stop_ms * hz / 1000 <= known[lo].before):
            raise ValueError("cadence command clocks do not cover the joined trace")
    reload_marks = window.get("markers") if window["name"] == "reload" else None
    if window["name"] == "reload":
        reload_phase(known[lo], reload_marks, hz)
        if (not reload_marks
                or not known[lo].before <= reload_marks["press_start_ms"] * hz / 1000
                <= reload_marks["aim_returned_ms"] * hz / 1000 <= end["end"][1]):
            raise ValueError("reload markers are outside the joined clock window")
    received = {d["picture"].ordinal for d in interior}
    if any(d["picture"] != known[d["picture"].ordinal].picture for d in interior):
        raise ValueError("a submitted picture did not match its ring identity")
    timing_ms, gaps, reloading_ms = timing(known, takes, interior, lo, hi, hz, reload_marks)
    lost = []
    for ordinal in range(lo + 1, hi):
        if ordinal in received:
            continue
        pub = known[ordinal]
        prev = next(d for d in reversed(interior) if d["picture"].ordinal < ordinal)
        following = next(d for d in interior if d["picture"].ordinal > ordinal)
        skipped_attempts = window["frames"][prev["index"] + 1:following["index"]]
        takes_next = takes[following["picture"].ordinal]
        if ordinal in takes:
            detail = dict(case="taken_without_submit", take=takes[ordinal])
        elif ordinal in observed:
            detail = dict(case="seen_without_take", observations=observed[ordinal])
        else:
            detail = placement(pub, prev)
        clocks = loss_clocks(pub, known[ordinal + 1], prev, following, hz)
        if collect_ms is not None:
            detail["seconds_from_collect_start"] = [round(t / hz - collect_ms / 1000, 6)
                                                     for t in (pub.before, pub.after)]
        lost.append(dict(id=pub.picture.id, publication=ordinal, present=pub.present, publish=[pub.before, pub.after],
                         previous_end=list(prev["end"]), previous_display=prev["display"],
                         intermediate_outcomes=dict(Counter(row["result"] for row in skipped_attempts)),
                         next_submitted=following["picture"].ordinal, successor=dict(
                             read=takes_next["read"], take=takes_next["at"], end=list(following["end"]),
                             display=following["display"], wait=list(following["wait"]),
                             present=known[following["picture"].ordinal].present),
                         reload_phase=reload_phase(pub, reload_marks, hz),
                         **clocks, **detail))
    return dict(scope="Both anchors were published and taken in this trace. Edge pictures are excluded. "
                      "The selection cutoff belongs to the preceding successful stereo submission.",
                first_publication=lo, last_publication=hi, epoch=start["epoch"], lease=start["lease"], qpc_hz=hz,
                fresh=len(received), repeated=len(interior) - len(received), xr_reused=sum(d["reused"] for d in interior),
                failed_copies_in_capture=failed_copies,
                xr_outcomes=dict(Counter(row["result"] for row in window["frames"][start["index"]:end["index"] + 1])),
                timing_ms=timing_ms, gaps=gaps, observed_reload_timing_ms=reloading_ms,
                lost_by_case=dict(Counter(row["case"] for row in lost)), lost=lost)


def replay(lab, key):
    result_path = data.evidence(lab, key)
    result = data.record(result_path)
    phases = dict(pairflow=["still", "turn"], pairreload=["aimed", "reload"], paircadence=["cadence"])
    expected = phases.get(result["trial"])
    if not expected:
        raise ValueError("expected a pairflow, pairreload or paircadence result")
    record = data.read(result_path.with_name("pair-flow.json"))
    if record.get("schema") != 1 or type(record.get("version")) is not int or type(record.get("pid")) is not int:
        raise ValueError("unsupported picture trace identity")
    names = [window.get("name") for window in record["windows"]]
    if names != expected[:len(names)] or (result["outcome"] == "passed" and names != expected):
        raise ValueError("picture trace windows disagree with this trial")
    windows = []
    for window in record["windows"]:
        item = dict(name=window["name"])
        try:
            item["trace"] = analyze(window)
        except (ValueError, AttributeError, IndexError, KeyError, TypeError, StopIteration) as exc:
            item["issue"] = str(exc) or "incomplete picture trace"
        windows.append(item)
    return dict(id=key, outcome=result["outcome"], windows=windows, scope="Host timing only. No GPU completion or display visibility inferred.")
