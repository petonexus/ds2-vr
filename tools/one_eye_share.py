"""What lab/trials/oneeyeshare.py does: how much larger the mod draws one eye alone (ds2/share_watch.h), what it shows and what it costs."""
import os
import re
import shutil

import pair_arrivals
from card_time import CardTime, spent

COUNTS = ("pairs", "own_made", "own_gaps", "own_no_motion", "xr_failures", "one_eye_single", "one_eye_both", "one_eye_skipped")
FAR, EACH, OUT = 50, 2.0, .25  # degrees to the side and back, seconds from one look to the next, and to its end: 200 degrees/s
LATE = 1.3                     # turns of a pair, as the mod counts it


def single_view(stage):
    """Allow the first pairs of a Performance opening to be drawn with both eyes. Older builds only told the option."""
    first = stage.ask("vr", "status")
    if "views_sent" not in first:
        return bool(first.get("one_eye"))
    if first.get("picture_form") != "one_eye":
        return False

    def sent():
        now = stage.ask("vr", "status")
        return (now.get("picture_form") == "one_eye" and now.get("one_eye") and now.get("views_sent") == 1
                and now.get("one_eye_single", 0) > first.get("one_eye_single", 0))

    stage.until("Performance sent a single view", sent, 30)
    return True


def starts(stage, keys):
    """What these numbers are now, as `set` wants them: a build may start with any of them on, so none is put back to 0."""
    known = stage.ask("get").get("values", {})
    return {key: f"{known.get(key, 0):g}" for key in sorted(keys)}


def whys(before, after):
    """Of the pairs between the two, how many had both eyes for what: one reason for each (Counts in src/ds2/one_eye.h)."""
    then = before.get("one_eye_whys", {})
    return {why: pairs - then.get(why, 0) for why, pairs in after.get("one_eye_whys", {}).items() if pairs > then.get(why, 0)}


def switches(stage):
    """What DS2VR_TRIAL_SET names, such as own.field=1,own.across=1.25, set for this trial. The stage puts them back in the end."""
    asked = dict(one.split("=") for one in os.environ.get("DS2VR_TRIAL_SET", "").split(",") if one)
    for key, value in asked.items():
        if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
    return asked


def glance(t):
    return FAR * max(0, 1 - abs(t % EACH - OUT) / OUT)


def order(stage, name, count=6, size=None):
    """Asks for the next `count` frames that the headset gets, and says how to find them."""
    view = stage.state()["recommendedViews"][0]
    tag, failures = f"{stage.folder.name}-{name}", stage.state()["captureFailures"]
    width, height = size or (view["width"], view["height"])
    stage.sim(f"capture size {width} {height}", f"capture tag {tag}", f"capture next {count}")
    return tag, failures


def collect(stage, name, found, count=6):
    capture, (tag, failures) = stage.sim_folder / "capture", found
    for stem in stage.arrived(capture, tag, failures, count)[0]:
        number = re.search(r"(?:_f([0-9]+))?$", stem)[1] or "0"  # one picture alone has no number
        for end in ("_left.png", "_right.png", ".json"): shutil.move(capture / (stem + end), stage.folder / f"{name}_f{number}{end}")
        (capture / (stem + "_sbs.png")).unlink(missing_ok=True)


def burst(stage, name, count=6, part=1, size=None):
    """Every frame the headset gets, in a row, as large as its view, or a `part` of that, or of a `size` of its own."""
    view = stage.state()["recommendedViews"][0]
    collect(stage, name, order(stage, name, count, size or (view["width"] // part, view["height"] // part)), count)


def weighed(stage, status, seconds, moves=None):
    """The statuses of these seconds, and what a pair took in them: how many a second, how many of them late, and the card's own time for one. `moves(t)`: what is told the simulator meanwhile, or nothing."""
    meter = CardTime()
    seen, a, began, due = [status()], meter.read(), stage.clock(), .5
    while (t := stage.clock() - began) < seconds:
        if moves and (lines := moves(t)): stage.sim_sample(*lines)
        if t >= due: due = t + .3; seen.append(status())
        stage.pause(.01 if moves else .1)
    seen.append(status())
    b, took, first, last, game = meter.read(), stage.clock() - began, seen[0], seen[-1], stage.state().get("pid")
    turn, pairs = 3 * last.get("display_period_ns", 11_111_111) / 1e6, last.get("pairs", 0) - first.get("pairs", 0)
    since = [pair.since / 1000 for pair in pair_arrivals.join(seen) if pair.since]
    card = sum(ms for (pid, _, engine), ms in spent(a, b).items() if pid == game and engine == "3D") if a and b else 0
    return seen, {"per_s": round(pairs / took, 1), "card_ms": round(card / max(1, pairs), 2), "late": sum(ms > LATE * turn for ms in since), "of": len(since)}


def run(stage):
    """The same view held at 80 %, as found, and at 80 % again, then fast looks around at both."""
    rows, status = {}, lambda: stage.ask("vr", "status")

    def part(name, seconds, aside=None):
        seen, cost = weighed(stage, status, seconds, aside and (lambda t: [f"head pose 0 1.7 0 {aside(t):.2f} 0 0"]))
        first, last = seen[0], seen[-1]
        rows[name] = {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS} | cost | {
                            "percent": [round(one.get("eye_percent", 0), 1) for one in seen], "share": last.get("eye_share"), "memory": last.get("game_memory"), "ended": last.get("pair_ended")}
        stage.note(rows=rows)
        return rows[name]

    def held(name, percent):
        if not stage.ask("vr", "share", percent).get("ok"): stage.unknown("this build does not find the share")
        stage.pause(2), part(name, 6), burst(stage, name)

    if not single_view(stage): stage.unknown("this opening draws both eyes")
    if status().get("picture_form") == "one_eye": stage.unknown("this form keeps the player's own size, 100 % was no sharper in it")
    original = starts(stage, {"own.single"})["own.single"]
    stage.head()
    for _ in range(30):  # its programs come first
        stage.pause(1)
        if status().get("one_eye_made", 0) > 30: break
    try:
        stage.ask("set", "own.single", "1")  # this comparison expects fast looks to draw both
        held("at80", "80")
        looks80 = part("looks80", 12, glance)
        stage.head(), stage.ask("vr", "share", "auto")
        climb = part("climb", 45)
        still = part("found", 6)
        burst(stage, "found")
        looks = part("looks", 12, glance)
        stage.head(), held("at80again", "80")
    finally:
        stage.ask("set", "own.single", original)
        stage.head(), stage.ask("vr", "share", "auto")
    top = still["percent"][-1]
    stage.expect(climb["percent"][0] < top and top > 80, f"one eye is drawn larger while the card has room: {top} %")
    stage.expect(still["one_eye_single"] > .9 * still["pairs"], "standing still, one eye is drawn")
    stage.expect(still["per_s"] >= rows["at80"]["per_s"] - .5, f"at the same pace: {still['per_s']} pairs a second, {rows['at80']['per_s']} at 80 %")
    stage.expect(looks["one_eye_both"] > 0 and min(looks["percent"]) <= 80, "a fast look is drawn with both eyes and with the player's own scale")
    stage.expect(looks["late"] <= looks80["late"] + 12, f"{looks['late']} of {looks['of']} pairs came late in the looks, {looks80['late']} of {looks80['of']} at 80 %")
    stage.expect(all(not row["one_eye_skipped"] for row in rows.values()), "no made eye was left out")
