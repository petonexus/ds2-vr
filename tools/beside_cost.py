"""What lab/trials/besidecost.py does. Work side by side is counted twice in the card's time, so the pairs a second of a full card judge it: 2688 wide eyes,
100 % drawn, and a headset so fast that the mod no longer holds the pairs near 30 a second. The made pictures come from either queue in turns; whichever is first in a pair of
visits is last in the next. A second queue could also make single pictures late while the mean gets better, so the longest waits are told beside it.
DS2VR_TRIAL_USUAL=1: the same with what he plays with, Today at 80 %.
DS2VR_TRIAL_SWITCH=lean or quads weighs another switch in the same way (WAYS). own.first (the mod's queue before the game's) and backdrop.rest (the soft surroundings
kept for half a second) were weighed so on 26 December 2026, gave nothing that could be told from chance, and went out.
A run that does not know when its pairs came says nothing of the switch: it is unknown, neither passed nor failed (`idle`).
DS2VR_TRIAL_PICTURES=1 takes the pictures only, and 0 the times only. Those of `lean` stand still in one place, one a visit: each lies beside one of its
own kind as often as beside one of the other, so what the wind and the light change is known. DS2VR_TRIAL_VISITS=8 is the shortest run that says something, 12 the usual."""
import os
import statistics

import gpu_meter
import pair_arrivals
from centre_ways import START
from one_eye_share import burst, collect, glance, order
from picture_forms import FIRST, HIS, as_he_sees

WAYS = {"beside": "own.beside", "lean": "picture.lean", "quads": "own.quads"}
WHOLE, USUAL = 3, 90
FREE = 152              # Hz of the simulated headset. Up to 151 the mod asks for about 30 pairs a second, a whole number of refreshes each (core/pair_pace.h): at 104 Hz
                        # 34.7, at 120 Hz 30, however fast the card is. On 26 December 2026 that hid what picture.lean gives. Past it nothing holds them
FASTER = .97            # of the time of a pair at 100 %, that one at 80 % may take at most: else it is not the card that sets the pace
COUNTS = ("pairs", "own_made", "own_gaps", "own_middles", "own_stood", "own_beyond", "frames_repeated", "xr_failures")
ORDER = (0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0)
# ms a pair that it has to give to be worth its place, each set before its first run
LESS = {"own.beside": .3, "picture.lean": .2, "own.quads": .2}
LATER = 1.0             # ms that the slowest twentieth of the pairs may take longer
LARGER = "made: the whole eye"
FEWEST = 20             # pairs of a visit whose wait is known: fewer have no twentieth


def idle(rows):
    """Why these visits, by their names, cannot say what the switch is worth. None: they can."""
    if few := [name for name, row in rows.items() if row["of"] < FEWEST]: return f"too few waits of pairs are known in {few}"
    return None


@as_he_sees
def run(stage):
    rows, status, way = {}, lambda: stage.ask("vr", "status"), WAYS[os.environ.get("DS2VR_TRIAL_SWITCH", "beside")]
    larger = False  # whether the form that is on makes them

    def switch(on):
        if not stage.ask("set", way, str(on)).get("ok"): stage.unknown(f"this build has no {way}")
        made = status().get("own_made", 0)
        stage.until("made pictures again", lambda: status().get("own_made", 0) > made + 6, 20)
        for _ in range(40 if larger else 0):
            if str(status().get("own_middle")).startswith(LARGER): return
            stage.pause(.5)
        if larger: stage.unknown("the larger eyes did not come back: too little of the card is free")

    def part(name, seconds, aside=None):
        began, seen, due = stage.clock(), [status()], .4
        while (t := stage.clock() - began) < seconds:
            if aside: stage.sim_sample(f"head pose 0 1.7 0 {aside(t):.2f} 0 0")
            if t >= due: due = t + .4; seen.append(status())
            stage.pause(.01 if aside else .1)
        seen.append(status())
        first, last, took = seen[0], seen[-1], stage.clock() - began
        before = (first.get("pair_load") or {}).get("last_pair") or 0  # the status knows three seconds of pairs, and those of the visit before are not this one's
        waits = sorted(pair.since / 1000 for pair in pair_arrivals.join(seen) if pair.since and pair.number > before)
        row = {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS}
        rows[name] = row | {"card_mb": gpu_meter.held(stage), "per_s": round(row["pairs"] / took, 2), "ms": round(statistics.fmean(waits) if waits else 1000 * took / max(1, row["pairs"]), 3), "busy": last.get("card_busy_percent"),
                            "slow_ms": round(waits[int(.95 * len(waits))], 2) if waits else 0, "worst_ms": round(waits[-1], 2) if waits else 0, "of": len(waits),
                            "limit": last.get("pair_limit_hz"), "larger": all(str(one.get("own_middle")).startswith(LARGER) for one in (first, last)),
                            "off": last.get("own_frames_off"), "late_ends": last.get("late_ends"), "steps": last.get("own_steps_us")}
        stage.note(rows=rows)
        return rows[name]

    usual, pictures, visits = os.environ.get("DS2VR_TRIAL_USUAL") == "1", os.environ.get("DS2VR_TRIAL_PICTURES"), ORDER[:int(os.environ.get("DS2VR_TRIAL_VISITS", len(ORDER)))]
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.head(), stage.pause(3)
    alike = way == "picture.lean" and pictures == "1"
    try:
        if pictures == "1" and way == "own.quads":  # (it does most for the larger eyes, so they are what is looked at)
            larger = True
            stage.ask("set", "picture.form", str(WHOLE)), stage.pause(6)
        for form in (str(WHOLE), FIRST) if alike else ():
            stage.ask("set", "picture.form", form), stage.pause(6)
            for turn, on in enumerate(ORDER[:8]): switch(on), stage.pause(.5), burst(stage, f"form{form}-{turn}-{on}", 1, size=HIS)
            part(f"form {form}", 2)
        for turn, on in enumerate((0, 1, 1, 0) if pictures != "0" and not alike else ()):  # the pictures first, at the usual pace: at rest, then in a row while the head turns
            switch(on), stage.head(), stage.pause(2), burst(stage, f"rest{turn}-{on}", 3, size=HIS)
            stage.sim("head pose 0 1.7 0 -20 0 0", "head orbit 60 9000"), stage.pause(.3)
            asked = order(stage, f"turn{turn}-{on}", 6)
            stage.pause(.4), stage.head(), collect(stage, f"turn{turn}-{on}", asked, 6)
            part(f"at rest {turn}-{on}", 3)
        if pictures == "1":
            stage.expect(not sum(row["xr_failures"] for row in rows.values()) and not any(row["off"] for row in rows.values()), "no frame failed, and the mod's frames stayed on")
            return
        larger = not usual
        if usual: stage.ask("vr", "share", "80"), switch(0), stage.pause(4)
        else: stage.ask("set", "picture.form", str(WHOLE)), stage.ask("vr", "share", "100"), switch(0), stage.pause(4)
        stage.sim(f"refresh {FREE}"), stage.pause(1)
        if (held := status().get("pair_limit_hz")) != 0: stage.unknown(f"the mod still holds the pairs at {held} a second")
        for share in (80, 100):
            stage.ask("vr", "share", str(share)), stage.pause(3), part(f"at {share} %", 4)
        some, full = rows["at 80 %"]["ms"], rows["at 100 %"]["ms"]
        if some > FASTER * full: stage.unknown(f"a pair takes {some} ms at 80 % and {full} at 100 %: something other than the card sets the pace")
        stage.ask("vr", "share", "80" if usual else "100"), stage.pause(2)
        for turn, on in enumerate(visits):
            switch(on), stage.pause(1)
            part(f"{turn:02d}-{on} still", 4), part(f"{turn:02d}-{on} looks", 4, glance), stage.head()
    finally:
        stage.sim(f"refresh {USUAL}"), stage.ask("set", way, START.get(way, "0")), stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.neutral()

    def gain(kind, key):
        """What each pair of visits says it gives, their mean and its error."""
        ms = [rows[f"{turn:02d}-{on} {kind}"][key] for turn, on in enumerate(visits)]
        each = [(ms[i] - ms[i + 1]) * (1 if visits[i + 1] else -1) for i in range(0, len(ms), 2)]
        return {"ms": round(statistics.fmean(each), 2), "error": round(statistics.stdev(each) / len(each) ** .5, 2), "each": [round(one, 2) for one in each]}

    kinds = ("still", "looks")
    gives, slow = {kind: gain(kind, "ms") for kind in kinds}, {kind: gain(kind, "slow_ms") for kind in kinds}
    stage.note(rows=rows, gives=gives, slow=slow, refresh=FREE)
    timed = {name: row for name, row in rows.items() if name[0].isdigit()}
    stage.expect(not sum(row["xr_failures"] for row in timed.values()) and not any(row["off"] for row in timed.values()), "no frame failed, and the mod's frames stayed on")
    if small := [name for name, row in timed.items() if not usual and not row["larger"]]: stage.unknown(f"the larger eyes were not there in {small}")
    if held := {name: row["limit"] for name, row in timed.items() if row["limit"] != 0}: stage.unknown(f"the mod held the pairs at so many a second: {held}")
    if why := idle(timed): stage.unknown(why)
    stage.expect(all(one["ms"] > -LATER for one in slow.values()), f"the slowest twentieth of the pairs comes no later: {slow}")
    stage.expect(statistics.fmean(one["ms"] for one in gives.values()) >= LESS[way] and all(one["ms"] > 2 * one["error"] for one in gives.values()),
                 f"a pair takes at least {LESS[way]} ms less with {way}: {gives}")
