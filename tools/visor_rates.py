"""Time real pairs, actual submissions and new pairs shown by the simulator under the mod's pacing.

One comparison holds Balanced at 80 percent. Every mode makes the same slow turn on the simulator's clock.
No pictures, game reload or change to the player's settings. Record failures by mode so a bad one cannot hide
the others. A missing card sample or an unsafe memory reading stops the trial.
"""
import os

import gpu_meter
import pair_arrivals
from card_time import CardTime, spent

MODES = ("90x3", "72x2", "72x3", "80x3", "120x4")
SECONDS, WAIT = 15, 5
COUNTERS = ("pairs", "frames", "frames_repeated", "stereo_unique", "own_made", "own_gaps", "xr_failures",
            "flat_or_fading", "invalid_projection", "interval_errors")


def guarded(stage):
    read = gpu_meter.meter.read() or {}
    used = read.get("used_mb")
    if not used or read.get("busy_percent") is None: stage.unknown("no board-wide card sample")
    if used >= gpu_meter.MOST: stage.unknown(f"the card holds {used} MB")
    return read


def measure(stage, mode, ago, meter):
    hz, every = map(int, mode.split("x"))
    target, period = hz / every, 1e9 / hz
    samples = []
    def take():
        game = stage.ask("vr", "status")
        samples.append((stage.clock(), game, guarded(stage)))

    first_frame = stage.state()
    a = meter.read()
    if not a: stage.unknown("no time on the card")
    take()
    while (left := SECONDS - (stage.clock() - samples[0][0])) > .0001:
        stage.pause(min(.35, left))
        take()
    b = meter.read()
    last_frame = stage.state()
    elapsed = samples[-1][0] - samples[0][0]
    game = first_frame.get("pid")
    if not b or not game or game != last_frame.get("pid"): stage.unknown("the game or its clock went away")
    ms = sum(value for (pid, _, engine), value in spent(a, b).items() if game == pid and engine == "3D")
    if ms <= 0: stage.unknown("the active game did not report 3D time")
    views = [view for _, view, _ in samples]
    cards = [card for _, _, card in samples]
    first, last = views[0], views[-1]
    issues = []
    def check(held, why):
        if not held: issues.append(why)

    def data(key):
        return [v.get(key) for v in views]

    check(all(v.get("state") == "eyes" and v.get("picture_form") == "sharp" and v.get("own_frames")
              and not v.get("frame_generation") and v.get("own_pace") == "the mod's" for v in views), "the picture or pacing changed")
    check(all(abs(v.get("eye_percent", 0) - 80) < 1 and v.get("sharpness_percent") == ago.get("sharpness_percent")
              and v.get("eye_height") == ago.get("eye_height") for v in views), "the picture size or filter changed")
    periods, limits = data("display_period_ns"), data("pair_limit_hz")
    if None in periods or None in limits or any(None in data(key) for key in COUNTERS): stage.unknown("missing VR counters")
    check(all(abs(p / period - 1) <= .005 for p in periods), "wrong display period")
    check(limits.count(round(target)) >= .95 * len(limits), "wrong camera limit")
    counts = {key: last[key] - first[key] for key in COUNTERS}
    check(all(x <= y for key in COUNTERS for x, y in zip(data(key), data(key)[1:])), "a counter restarted")
    check(not any(counts[k] for k in ("xr_failures", "flat_or_fading", "invalid_projection", "interval_errors")), "interrupted stereo")
    pairs, frames = counts["pairs"], counts["frames"]
    display_hz = frames / elapsed
    if "endFrames" not in first_frame or "endFrames" not in last_frame: stage.unknown("the simulator did not count its frames")
    simulator_hz = (last_frame["endFrames"] - first_frame["endFrames"]) / elapsed
    check(all(abs(rate / hz - 1) <= .02 for rate in (display_hz, simulator_hz)), "the display could not hold the requested rate")
    check(counts["frames_repeated"] <= .01 * frames, "too many repeated frames")
    check(counts["own_made"] >= .90 * pairs * (every - 1), "too few made frames")
    check(abs(pairs / elapsed - target) <= .5, "the pairs did not keep up")
    start = (first.get("pair_load") or {}).get("last_pair")
    if start is None: stage.unknown("missing timing of individual pairs")
    gaps = [p.since for p in pair_arrivals.join(views) if p.number > start and p.since]
    rate = len(gaps) * 1e6 / sum(gaps) if gaps else 0
    check(.95 * pairs <= len(gaps) <= 1.05 * pairs and abs(rate - target) <= .5, "insufficient or uneven arrival of pairs")
    hist = [(v.get("display_pulses") or {}).get("new_every") for v in views]
    if not all(h and len(h) == 8 for h in hist): stage.unknown("no display histogram")
    check(all(x <= y for a, b in zip(hist, hist[1:]) for x, y in zip(a, b)), "the display histogram restarted")
    pulses = [y - x for x, y in zip(hist[0], hist[-1])]
    total = sum(pulses)
    hitches = sum(pulses[every + 2:])
    check(.95 * pairs <= total <= 1.05 * pairs and abs(total - counts["stereo_unique"]) <= 2, "missing displayed pairs")
    check(pulses[every] >= .80 * total and hitches <= .01 * total, "uneven spacing of new pairs")
    return counts | dict(mode=mode, passed=not issues, issues=issues, seconds=round(elapsed, 3), period_ns=[min(periods), max(periods)],
                         limits_hz=sorted(set(limits)), target_pairs_per_s=round(target, 3), pairs_per_s=round(pairs / elapsed, 2),
                         timed_pairs=len(gaps), arrival_per_s=round(rate, 2), p95_pair_ms=pair_arrivals.middle(gaps, .95) if gaps else None,
                         display_hz=round(display_hz, 2), simulator_hz=round(simulator_hz, 2), new_every=pulses, hitches=hitches,
                         card_ms=round(ms / max(1, pairs), 2), budget_ms=round(1000 / target, 2),
                         busy_percent=round(sum(c["busy_percent"] for c in cards) / len(cards), 1),
                         peak_mb=max(c["used_mb"] for c in cards))


def run(stage):
    modes = os.environ.get("DS2VR_TRIAL_RATES", ",".join(MODES)).split(",")
    visits = os.environ.get("DS2VR_TRIAL_RATE_VISITS", "2")
    if visits not in ("1", "2") or len(set(modes)) != len(modes) or not set(modes) <= set(MODES):
        stage.unknown("choose one or two visits and distinct modes from " + ", ".join(MODES))
    first = stage.ask("vr", "status")
    if not first.get("own_frames") or first.get("picture_form") != "sharp" or first.get("state") != "eyes":
        stage.unknown("start in stereo with Balanced and the mod's frames")
    previous = round(1e9 / (first.get("display_period_ns") or 1))
    if not 60 <= previous <= 144: stage.unknown("no ordinary initial display clock to restore")
    share = stage.ask("vr", "share")
    if not share.get("ok"): stage.unknown("the render scale is unavailable")
    original = str(round(share["eye_percent"])) if share["chosen"] else "auto"
    switches = any(mode.startswith("72x") for mode in modes)
    before = stage.ask("vr", "triple72").get("triple72") if switches else None
    if switches and not isinstance(before, bool): stage.unknown("this build cannot select both rates at 72 Hz")
    meter, rows, peak = CardTime(), [], guarded(stage)["used_mb"]
    stage.note(eye_height=first.get("eye_height"), filter_percent=first.get("sharpness_percent"), scene=stage.context.get("scene"))
    try:
        if not stage.ask("vr", "share", "80").get("ok"): stage.unknown("the scale could not be held at 80")
        for mode in modes + (modes[::-1] if visits == "2" else []):
            hz = int(mode.split("x")[0])
            if hz == 72:
                want = mode == "72x3"
                answer = stage.ask("vr", "triple72", str(int(want)))
                if not answer.get("ok") or answer.get("triple72") != want: stage.unknown("the 72 Hz choice did not stick")
            stage.sim(f"refresh {hz}", "head pose 0 1.7 0 -30 0 0")
            for _ in range(WAIT * 4):
                stage.pause(.25)
                peak = max(peak, guarded(stage)["used_mb"])
            stage.sim(f"head orbit 4 {SECONDS * 1000}")
            rows.append(measure(stage, mode, first, meter))
            peak = max(peak, rows[-1]["peak_mb"])
            stage.note(visits=rows, peak_mb=peak)
    finally:
        stage.neutral()
        if switches: stage.ask("vr", "triple72", str(int(before)))
        stage.ask("vr", "share", original)
        stage.sim(f"refresh {previous}")
    tested = {mode: all(row["passed"] for row in rows if row["mode"] == mode) for mode in modes}
    stage.note(tested=tested)
    stage.expect(all(tested.values()), "clock and card held in every visit, untested modes " + ", ".join(k for k, ok in tested.items() if not ok))
