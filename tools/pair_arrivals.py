"""When each pair of a session came, and which threads of the game worked, from the statuses that a run keeps.

    python tools/pair_arrivals.py <run folder or headset.jsonl> [--from SECONDS] [--to SECONDS]

`pair_load.last_pairs` in `vr status` holds the last pairs one by one, in microseconds: [from the camera before to its own, from its
camera to the present, to the card being done with it, to the refresh that first showed it]. `last_pair` is the number of the last
one. Only the mod's own frames measure the third. `display_links` says which displays skipped a pair or came after a break.
A long interval counts even when it is rare. A hole in the record says nothing about its duration.
The first display of a pair and the start of its camera use different clocks.
"""
import argparse
import collections
import json
import sys
from bisect import bisect_right
from pathlib import Path

Pair = collections.namedtuple("Pair", "number since present finished seen previous", defaults=[None])
Interval = collections.namedtuple("Interval", "start end shown game")


def join(statuses):
    """All pairs in their order, each once, as the last status that knew it has it. `since` is None after a gap in the record."""
    known, first, highest = {}, set(), 0
    for status in statuses:
        load = status.get("pair_load") or {}
        rows, last = load.get("last_pairs") or [], load.get("last_pair")
        if last is None:
            continue
        if last < highest:  # the mod began anew
            break
        highest = last
        links = load.get("display_links") or {}
        for at, row in enumerate(rows):
            number = last - len(rows) + 1 + at
            if at == 0 and number not in known:
                first.add(number)  # its camera before is not in the record
            since = known[number].since if at == 0 and number in known else row[0]
            known[number] = Pair(number, since, row[1], row[2], row[3] if len(row) > 3 else 0, links.get(str(number)))
    return [pair._replace(since=None) if number in first else pair for number, pair in sorted(known.items())]


def intervals(pairs):
    """Elapsed time on each clock between first displays. Only a recorded link can cross an unseen pair."""
    last, since, previous = None, 0, 0
    for pair in pairs:
        if pair.since is None or pair.number != previous + 1 or pair.previous == 0:
            last = None
        previous = pair.number
        since += pair.since or 0
        if not pair.seen:
            continue
        start = pair.number - 1 if pair.previous is None else pair.previous
        if last and last.number == start:
            us = since + pair.seen - last.seen
            if us > 0:
                yield Interval(start, pair.number, us, since + pair.present - last.present)
        last, since = pair, 0


def shown_intervals(pairs):
    """Time between first displays, in us. Both offsets are relative to their own cameras."""
    return (gap.shown for gap in intervals(pairs))


def display_jumps(pairs, steps):
    """Link skips only. Compare individual Present calls with the jump and at most two following first displays."""
    known = {pair.number: pair for pair in pairs}
    for i, gap in enumerate(steps):
        skipped = gap.end - gap.start - 1
        if skipped < 1:
            continue
        # A burst can arrive at the previous predicted display time. The long interval can come one
        # or two pairs later. Never borrow a pause from a new jump, an interrupted link or a menu.
        peak, last = gap, gap.end
        for following in steps[i + 1:i + 3]:
            if following.start != last or following.end != last + 1:
                break
            last = following.end
            if following.shown > peak.shown:
                peak = following
        # gap.game crosses every intermediate pair. Compare consecutive calls on the game clock instead.
        longest = 0
        for number in range(gap.start + 1, peak.end + 1):
            a, b = known[number - 1], known[number]
            dt = b.since + b.present - a.present
            if a.present <= 0 or b.present <= 0 or dt <= 0:
                longest = 0
                break
            longest = max(longest, dt)
        yield dict(before=gap.start, after=gap.end, skipped=skipped, peak_pair=peak.end,
                   peak_ms=peak.shown / 1000, longest_present_ms=longest / 1000 if longest else None)


def refreshes(pairs, period_ms):
    """How many refreshes after the pair before each one was first shown, as a histogram."""
    return dict(sorted(collections.Counter(round(us / 1000 / period_ms) for us in shown_intervals(pairs)).items()))


def lost(pairs):
    """Pairs that were presented and never taken, although a later one was: each breaks the frames that are made between pairs."""
    taken = max((p.number for p in pairs if p.seen), default=0)
    first = min((p.number for p in pairs if p.seen), default=0)
    return sum(not p.finished and not p.seen for p in pairs if first < p.number < taken)


def busiest(statuses):
    """Each thread's mean share of one core, in percent, the busiest first."""
    shares, times = collections.defaultdict(list), 0
    seen = None
    for status in statuses:
        threads = status.get("threads") or {}
        if not threads or threads == seen:  # it is read every two seconds, and may be asked for more often
            continue
        seen, times = threads, times + 1
        for number, name, percent in threads["busiest"]:
            shares[number, name].append(percent)
    return sorted(((round(sum(v) / times, 1), name) for (_, name), v in shares.items()), reverse=True) if times else []


def middle(values, part=.5):
    values = sorted(values)
    return round(values[min(len(values) - 1, int(len(values) * part))] / 1000, 1) if values else None


def session(status):
    return (status.get("pair_path") or {}).get("xr_session_generation")


def changed_between(before, now):
    """A short switch out of stereo or a new board camera can fall entirely between two polls."""
    return [key for key in ("flat_or_fading", "board_visit") if before.get(key) != now.get(key)]


def stretches(statuses, after=0, uncertain=None):
    """Keep each ring entry once. A menu, new clock or restart breaks the link to the preceding camera."""
    batch, clock, last, epoch = [], None, after or 0, None
    for status in statuses:
        number = (status.get("pair_load") or {}).get("last_pair")
        playing = status.get("on", True) and status.get("state", "eyes") == "eyes"
        current = (status.get("display_period_ns") or 0, status.get("pair_limit_hz") or 0) if playing else None
        restart = number is not None and number < last
        # There is no timestamp for the exact switch in the retained ring. Do not assume it was at the
        # start of the poll. Keep the whole ambiguous interval separately, including any real pauses.
        detour = (batch and current and not restart and session(status) == epoch
                  and changed_between(batch[-1], status))
        if detour and uncertain is not None:
            uncertain.extend(p for p in join([batch[-1], status]) if p.number > max(after, last))
        if restart or current != clock or session(status) != epoch or detour:
            if batch:
                yield clock, new_pairs(batch, after), batch
            batch, clock, after = [], current, 0 if restart else last
            if detour and number is not None:
                after = number
            epoch = session(status)
        if current:
            batch.append(status)
        if number is not None:
            last = number
    if batch:
        yield clock, new_pairs(batch, after), batch


def new_pairs(batch, after):
    pairs = [p for p in join(batch) if p.number > after]
    if pairs:
        pairs[0] = pairs[0]._replace(since=None)
    return pairs


def milliseconds(values):
    return dict(middle=middle(values), p5=middle(values, .05), p95=middle(values, .95),
                p99=middle(values, .99) if len(values) >= 100 else None, max=middle(values, 1))


def recoveries(gaps, period_ns, every):
    """From the last good display through a late one to three consecutive displays back on pace. Never span a gap."""
    previous, elapsed, timely, late, unfinished = 0, 0, 0, 0, 0
    recovered = []
    for gap in gaps:
        if previous != gap.start and elapsed:
            unfinished += 1
            elapsed = 0
        previous = gap.end
        if round(gap.shown * 1000 / period_ns) > every:
            late += 1
            timely = 0
            elapsed += gap.shown
        elif elapsed:
            timely += 1
            elapsed += gap.shown
            if timely == 3:
                recovered.append(elapsed)
                elapsed = 0
    return late, recovered, unfinished + int(bool(elapsed))


def matched_hitches(statuses, gaps):
    """Each retained hitch once. Older runs lack numbers, so require an unambiguous match on both clocks."""
    by_number, by_time = {}, collections.defaultdict(list)
    for gap in gaps:
        by_number[gap.end] = gap
        by_time[gap.shown // 1000].append(gap)
    used, seen = set(), set()
    for status in statuses:
        for event in status.get("hitches") or []:
            number = event.get("pair_number")
            key = number, event.get("shown_gap_ms"), event.get("game_gap_ms")
            if key in seen or None in key[1:]:
                continue
            seen.add(key)
            shown, game = key[1] * 1000, key[2] * 1000
            if number is not None:
                candidates = [by_number[number]] if number in by_number else []
            else:
                millisecond = int(shown // 1000)
                candidates = [gap for ms in range(millisecond - 1, millisecond + 2) for gap in by_time.get(ms, ())]
            # The two offsets and each intervening camera interval were rounded to microseconds.
            hits = [g for g in candidates if abs(shown - g.shown) <= 12 and abs(game - g.game) <= 12]
            if len(hits) == 1 and hits[0].end not in used:
                used.add(hits[0].end)
                yield dict(event, pair_number=hits[0].end, match="number" if number else "timing estimate")


def gameplay_links(steps, batch):
    """Keep each complete chain apart. An interval touching an open panel is ambiguous."""
    i = 0
    active, last_seen, last_blocked = True, 0, 0
    for row in batch:
        playing = row.get("first_person", True) and not row.get("panel")
        last = (row.get("pair_load") or {}).get("last_pair")
        if last is not None:
            last_seen = last
        if last is None or not playing:
            # Even if the panel closes at the same pair number, the next link
            # can still span the entire time it was open.
            last_blocked = last_seen
            active = False
            continue
        while i < len(steps) and steps[i].end <= last:
            if active and steps[i].start > last_blocked:
                yield steps[i]
            i += 1
        active = True


def display_windows(stretches_at_rate):
    """Count distinct first displays in (start, start + 1s] after every linked display. Starts overlap."""
    result = dict(complete=0, fewest=None, after_pair=None, below_10=0, at_most_8=0, two_seconds_at_most_8_each=0)

    def measure(points, starts):
        for i, pair in enumerate(starts):
            until = points[i] + 1_000_000
            if until > points[-1]:
                break
            end = bisect_right(points, until, i + 1)
            count = end - i - 1
            result["complete"] += 1
            if result["fewest"] is None or count < result["fewest"]:
                result.update(fewest=count, after_pair=pair)
            if count < 10:
                result["below_10"] += 1
            if count <= 8:
                result["at_most_8"] += 1
                until += 1_000_000
                if until <= points[-1] and bisect_right(points, until, end) - end <= 8:
                    result["two_seconds_at_most_8_each"] += 1

    for steps, batch in stretches_at_rate:
        points, starts, last = [0], [], None
        for gap in gameplay_links(steps, batch):
            if last is not None and gap.start != last:
                measure(points, starts)
                points, starts = [0], []
            starts.append(gap.start)
            points.append(points[-1] + gap.shown)
            last = gap.end
        measure(points, starts)
    return result


def summary(statuses, after=0):
    all_pairs, shown, counts = [], [], collections.Counter()
    uncertain = []
    clocks, hitches, jumps = collections.defaultdict(list), [], []
    gaps = missing = 0
    previous = None
    for (period_ns, rate), pairs, batch in stretches(statuses, after, uncertain):
        all_pairs.extend(pairs)
        missing += lost(pairs)
        gaps += sum(b.number != a.number + 1 for a, b in zip(pairs, pairs[1:]))
        steps = list(intervals(pairs))
        jumps.extend(display_jumps(pairs, steps))
        durations = [gap.shown for gap in steps]
        hitches.extend(matched_hitches(batch, steps))
        shown.extend(durations)
        if durations and period_ns > 0:
            counts.update(round(us * 1000 / period_ns) for us in durations)
            if rate > 0:
                # A new limit starts a new batch. Its first poll can still cover the time
                # a panel was open. Carry the previous poll for gameplay_links only.
                if previous is not None and session(previous) == session(batch[0]):
                    last = (previous.get("pair_load") or {}).get("last_pair")
                    if last is None or last < pairs[0].number:
                        batch = [previous, *batch]
                clocks[period_ns, rate].append((steps, batch))
        previous = batch[-1]
    pace = []
    for (period_ns, rate), stretches_at_rate in clocks.items():
        # Use the active pair limit even at 72 Hz, where either 2 or 3 refreshes are normal.
        every = round(1e9 / period_ns / rate)
        late = unfinished = 0
        restored = []
        for steps, _ in stretches_at_rate:
            missed, recovered, open_ends = recoveries(steps, period_ns, every)
            late += missed
            restored.extend(recovered)
            unfinished += open_ends
        seconds = sum(gap.shown for steps, _ in stretches_at_rate for gap in steps) / 1e6
        pace.append(dict(pairs_hz=rate, display_period_ns=period_ns, refreshes_per_pair=every,
                         observed=sum(len(steps) for steps, _ in stretches_at_rate), late=late, seconds=round(seconds, 3),
                         display_windows=display_windows(stretches_at_rate),
                         late_per_minute=round(60 * late / seconds, 2), recovered=len(restored),
                         unfinished=unfinished, recovery_ms=milliseconds(restored)))
    return dict(pairs=len(all_pairs), gaps_in_record=gaps, uncertain_pairs=len(uncertain),
                interrupted_camera_ms=milliseconds([p.since for p in uncertain if p.since and p.since > 0]),
                camera_to_camera_ms=milliseconds([p.since for p in all_pairs if p.since and p.since > 0 and p.previous != 0]),
                camera_to_present_ms=milliseconds([p.present for p in all_pairs if p.present > 0]),
                camera_to_finished_ms=milliseconds([p.finished for p in all_pairs if p.finished > 0]),
                first_shown_ms=milliseconds(shown), refreshes=dict(sorted(counts.items())), pace=pace,
                recorded_hitches=len(hitches), worst_hitches=sorted(hitches, key=lambda h: -h["shown_gap_ms"])[:16],
                display_jumps=len(jumps), skipped_pairs=sum(j["skipped"] for j in jumps),
                worst_jumps=sorted(jumps, key=lambda j: -j["peak_ms"])[:16],
                lost=missing, threads=busiest(statuses)[:8])


SETTINGS = ("display_period_ns", "pair_limit_hz", "picture_form", "eye_percent", "eye_width", "eye_height",
            "render_scale_percent", "pico_limit_percent", "sharpness_percent", "own_frames", "frame_generation")
COUNTERS = ("pairs", "frames", "frames_repeated", "own_made", "own_plain", "own_guides_refused", "one_eye_single",
            "one_eye_both", "one_eye_made", "one_eye_skipped", "two_view_pairs", "xr_failures")


def delta(rows, key):
    values = [row.get(key) for row in rows]
    if None in values or any(new < old for old, new in zip(values, values[1:])):
        return None
    return values[-1] - values[0]


def portion(samples):
    """Only complete, uninterrupted gameplay windows can supply a comparison rate. Keep the raw clocks distinct."""
    statuses = [vr for _, vr, _ in samples]
    loads = [vr.get("pair_load") or {} for vr in statuses]
    elapsed = samples[-1][0] - samples[0][0]
    settings = {key: statuses[0].get(key) for key in SETTINGS}
    counts = {key: delta(statuses, key) for key in COUNTERS}
    why = [key for key in SETTINGS if any(vr.get(key) != settings[key] for vr in statuses)]
    settings["xr_session_generation"] = session(statuses[0])
    if any(session(vr) != settings["xr_session_generation"] for vr in statuses):
        why.append("xr_session_generation")
    if any(not vr.get("on", True) or vr.get("state") != "eyes" for vr in statuses):
        why.append("outside gameplay")
    why.extend(sorted({key for vr in statuses[1:] for key in changed_between(statuses[0], vr)}))
    if not settings["display_period_ns"] or elapsed <= 0:
        why.append("clock unavailable")
    if counts["pairs"] is None or counts["frames"] is None or delta(loads, "last_pair") is None:
        why.append("counter reset or absent")
    camera_count = delta(loads, "pairs")

    def per_camera(key):
        us = delta(loads, key)
        return round(us / camera_count / 1000, 2) if camera_count and us is not None and not why else None

    game = delta([{"frames": frames} for _, _, frames in samples], "frames")
    return dict(seconds=round(elapsed, 3), interruptions=why, settings=settings, counts=counts,
                pairs_hz=round(counts["pairs"] / elapsed, 2) if not why else None,
                game_hz=round(game / elapsed, 2) if game is not None and elapsed > 0 else None,
                camera_cpu_ms=per_camera("camera_cpu_us"), present_to_camera_ms=per_camera("present_to_camera_us"),
                arrivals=summary(statuses, after=loads[0].get("last_pair") or 0))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run", type=Path)
    parser.add_argument("--from", dest="start", type=float, default=0, help="seconds after the first status")
    parser.add_argument("--to", type=float, default=float("inf"))
    options = parser.parse_args(argv)
    path = options.run / "headset.jsonl" if options.run.is_dir() else options.run
    rows = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]
    start = rows[0]["at"] if rows else 0
    before = next((row for row in reversed(rows) if row["at"] - start < options.start), {})
    rows = [row for row in rows if options.start <= row["at"] - start <= options.to]
    if not any(row.get("on") for row in rows):
        sys.exit("no status of a session in that stretch")
    for key, value in summary(rows, (before.get("pair_load") or {}).get("last_pair", 0)).items():
        print(f"{key}: {value}")


if __name__ == "__main__":
    main()
