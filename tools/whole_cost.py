"""What lab/trials/wholecost.py and lab/trials/wholecalm.py do: the form with the whole of each eye larger (ds2/picture_form.h) against the
crisper middle, by what a pair costs the card, and by how much the picture shimmers. Both go there and back in one opening, since two openings differ by more."""
import os
import statistics

import pair_arrivals
from card_time import CardTime, spent
from centre_ways import START, ways
from one_eye_share import LATE, burst, glance
from picture_forms import COUNTS, FIRST, HIS, KEYS, as_he_sees
from versus import Versus, legs

SHARP, ONE, WHOLE = 4, 2, 3
LARGER = {WHOLE: "made: the whole eye", ONE: "made: what each eye is shown"}  # by what the status says of them
# ms a pair that the larger eyes may cost more and still open the game: .3 is the goal of R42, and past .6 the crisper middle stays (set on 26 December 2026,
# before the run that is held against it; 1.0 until then, and they cost 1.75).
MORE, PACE = .6, 29.5
USUAL, FREE = 90, 104               # Hz of the simulated headset, and one at which the card is the limit
ROW = (1290, 1380)                  # of an eye in a row of pictures that keeps the headset's rhythm
LOOKS = {"feet": (75, -40), "far": (30, 5)}  # yaw and pitch


@as_he_sees
def cost(stage):
    """DS2VR_TRIAL_WAY: not the larger eyes but this switch (centre_ways.py), as `lean=1`, off and on in the form DS2VR_TRIAL_FORM, 4 if it is not told.
    `whole` is then with it and `sharp` without. The same view of each is kept as large as he sees it. `lean=1` must cost no more than without it."""
    meter, rows, game, status = CardTime(), {}, stage.state().get("pid"), lambda: stage.ask("vr", "status")
    (way, asked), = ways(os.environ.get("DS2VR_TRIAL_WAY", "none"))
    base, most = int(os.environ.get("DS2VR_TRIAL_FORM", SHARP)) if asked else SHARP, 0 if "picture.lean" in asked else MORE

    def part(name, seconds, aside=None):
        """One look, from a second after it began."""
        began, due, seen, a = stage.clock(), 1.0, [], None
        while (t := stage.clock() - began) < seconds + 1:
            if aside: stage.sim_sample(f"head pose 0 1.7 0 {aside(t):.2f} 0 0")
            if t >= due:
                due = t + .5
                seen.append(status())
                if a is None: a, since = meter.read(), stage.clock()
            stage.pause(.01 if aside else .1)
        seen.append(status())
        b, took, first, last = meter.read(), stage.clock() - since, seen[0], seen[-1]
        turn = 3 * last.get("display_period_ns", 11_111_111) / 1e6
        waits = [pair.since / 1000 for pair in pair_arrivals.join(seen) if pair.since]
        card = sum(ms for (pid, _, engine), ms in spent(a, b).items() if pid == game and engine in ("3D", "Compute")) if a[0] and b[0] else 0
        row = {key: last.get(key) for key in KEYS} | {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS}
        rows[name] = row | {"per_s": round(row["pairs"] / took, 1), "card_ms": round(card / max(1, row["pairs"]), 2), "late": sum(ms > LATE * turn for ms in waits), "of": len(waits),
                            "steps": last.get("game_steps_us"), "own_steps": last.get("own_steps_us")}
        stage.note(rows=rows)

    def visit(form, turn):
        larger = form == WHOLE
        name = f"{'whole' if larger else 'sharp'}{turn}"
        stage.sim(f"refresh {USUAL}"), stage.ask("vr", "share", "80")
        for key, value in ({"picture.form": str(base if asked else form)} | {key: value if larger else "0" for key, value in asked.items()}).items():
            if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
        stage.head(), stage.pause(5)
        part(f"{name} still", 4)
        if asked: stage.pause(1), burst(stage, name, 3, size=HIS), stage.pause(3)
        part(f"{name} looks", 6, glance)
        for way in (1, -1): stage.stick(0, way), part(f"{name} walk{way:+}", 3, glance)
        stage.stick(0, 0), stage.head()
        stage.sim(f"refresh {FREE}"), stage.ask("vr", "share", "100"), stage.pause(2)
        part(f"{name} full", 5), part(f"{name} full looks", 5, glance), stage.head()

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.head(), stage.pause(3)
    faults = {key: status().get(key, 0) for key in ("xr_failures", "one_eye_skipped")}
    try:
        for turn, form in enumerate((SHARP, WHOLE, WHOLE, SHARP), 1): visit(form, turn)
    finally:
        stage.stick(0, 0), stage.sim(f"refresh {USUAL}")
        for key in (*asked, "picture.form"): stage.ask("set", key, START.get(key, "0"))
        stage.ask("vr", "share", "auto"), stage.neutral()
    usual = {name: row for name, row in rows.items() if " full" not in name}
    mean = lambda form, key, of: round(statistics.fmean(row[key] for name, row in of.items() if name.startswith(form)), 2)
    full = {name: row for name, row in rows.items() if name not in usual}
    more = {"usual": round(mean("whole", "card_ms", usual) - mean("sharp", "card_ms", usual), 2), "full": round(mean("whole", "card_ms", full) - mean("sharp", "card_ms", full), 2)}
    spread = {form: round(abs(one - two) / 2, 2) for form, (one, two) in {form: [mean(f"{form}{turn}", "card_ms", usual) for turn in turns] for form, turns in (("sharp", (1, 4)), ("whole", (2, 3)))}.items()}
    stage.note(way=way, rows=rows, more_ms=more, spread_ms=spread, full_per_s={form: mean(form, "per_s", full) for form in ("sharp", "whole")})
    larger = {name: str(row["own_middle"]).startswith("made: the whole eye") for name, row in rows.items()}
    stage.expect(all(seen == (base == WHOLE if asked else name.startswith("whole")) for name, seen in larger.items()), f"the whole of each eye is larger in its form alone: {larger}")
    stage.expect(all(status().get(key, 0) == was for key, was in faults.items()), "nothing failed")
    stage.expect(all(row["per_s"] >= PACE for row in usual.values()), f"{PACE} pairs a second in all: " + ", ".join(f"{name} {row['per_s']}" for name, row in usual.items()))
    stage.expect(all(row["card_ms"] for row in rows.values()) and more["usual"] <= most, f"a pair costs the card {more['usual']:+} ms against the crisper middle, at most {most:+} (spread {spread})")


@as_he_sees
def calm(stage, turns=8, against=WHOLE):
    """Rows of pictures in both forms, in turns: whichever comes first in a pair of visits comes last in the next. The hands hang down."""
    judge = Versus(stage)
    judge.watch.stop()
    try:
        stage.ask("vr", "share", "80")
        stage.hands((-.3, .8, .1, 0, 0, 0), (.3, .8, .1, 0, 0, 0))
        for visit in range(2 * turns):
            form = against if visit % 4 in (1, 2) else SHARP
            if not stage.ask("set", "picture.form", str(form)).get("ok"): stage.unknown("this build has no forms of the picture")
            stage.pause(2)
            stage.expect(str(stage.ask("vr", "status").get("own_middle")).startswith(LARGER[against]) == (form == against), "the form that was asked for is there")
            judge.label = f"way{form}n{visit:02d}-"
            for name, (yaw, pitch) in LOOKS.items():
                judge.burst(f"still{name}", 7, ROW, legs((0, (f"head pose 0 1.7 0 {yaw} {pitch} 0",))), at=.8)
                judge.burst(f"slow{name}", 7, ROW, legs((0, (f"head pose 0 1.7 0 {yaw - 8} {pitch} 0",)), (.05, ("head orbit 8 4000",))), at=.8)
        failed = stage.ask("vr", "status").get("xr_failures", 0)
    finally:
        stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto")
        judge.close()
    stage.expect(not failed, "no frame of the headset failed")
