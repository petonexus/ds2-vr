"""What lab/trials/handstop.py does. During an R40 headset check with one rendered eye, a fist turned and stopped,
and then the glove alone stood up to 2 cm aside for a few pictures. Each stop here is read in three places, in the order that one follows the other: where
the arms are, where the drawn eye stands over the body, and what the headset is shown. The first that moves is at fault."""
import collections
import json
import math
import os
import statistics

import numpy as np
from PIL import Image

import one_eye_pops
from body_measure import minus
from one_eye_share import collect, order, starts
from picture_forms import FIRST, HIS, LENS

WAYS = "single=1;single=2;single=0;single=1,past_late=0"  # own.*, DS2VR_TRIAL_WAYS names others. single=0: both eyes all the time
STOPS, VISITS = 6, 2  # of each way in a visit; DS2VR_TRIAL_STOPS names another number
# His turn from the motion log, in the simulator's own terms: 113 degrees in .7 s, 300 a second at the fastest, the head still and the left arm down.
STAND = "head pose 0 1.7 0 0 -3 -3", "hand l grip pose -0.25 0.85 0.07 6 3 31"
AWAY, BEFORE, AFTER, MS = "hand r grip pose 0.3 0.8 0.1 0 0 0", "0.04 1.48 -0.37 -132 86 -171", "0.04 1.49 -0.365 134 -20 -119", 700
READ, ASKED = 1.5, (.65, 1.)     # seconds from the start of a turn: read so long, and the pictures asked for then, by turns
FRAMES, SIZE = 32, (HIS[0] // 4, HIS[1] // 4)  # refreshes in a row: the simulator refuses more
METRES, PIXELS = .004, 3         # that count as aside. A pixel is 1.2 mm at his fist; the two jumps in his recording were about 17 and 7 of them
REACH, AROUND = 24, (.4, .92, .2, .92)  # pixels looked at to each side, and where in the picture the fist is: top, bottom, left, right
GLOVE, MANY, FEW = 25, 300, 9    # grey levels against the picture without the hand; pixels of the glove, and readings, at least
SIDES = "left", "right"


def over_body(frame, mark):
    """The drawn eye from the body's root, along its right, its front and its up, as the arms are told."""
    away, front, up = minus(mark[2:], frame[20:23]), frame[23:26], frame[26:29]
    right = [front[j] * up[k] - front[k] * up[j] for j, k in ((1, 2), (2, 0), (0, 1))]
    return [sum(a * b for a, b in zip(away, axis)) for axis in (right, front, up)]


def places(arms, views):
    """The glove from the eyes, [(ms, metres)]: as the mod had it (`solved`), as the game gave it back, ten times a second (`written`), and from
    the eye that the pair was drawn for (`drawn`)."""
    found = {"solved": {}, "written": {}, "drawn": {}}
    views = [row for row in views if len(row[0]) == 29 and len(row[1]) == 5]
    for one in arms:
        now, back = (one.get("retarget") or {}).get("current") or {}, one.get("written") or {}
        wrist, eyes = (now.get("right") or {}).get("wrist"), (now.get("anchor") or {}).get("eyes")
        if not wrist or not eyes: continue
        found["solved"][now["tick"]] = minus(wrist, eyes)
        view = min(views, key=lambda row: abs(row[1][0] - now["tick"]), default=None)
        if view and abs(view[1][0] - now["tick"]) <= 50: found["drawn"][now["tick"]] = minus(wrist, over_body(*view))
        tip, stood = (((back.get("fingertips") or {}).get("right") or {}).get("middle") or {}).get("model"), (back.get("anchor") or {}).get("eyes")
        if tip and stood: found["written"][back["tick"]] = minus(tip, stood)
    return {name: sorted(rows.items()) for name, rows in found.items()}


def aside(track, most, known=None):
    """How far a glove leaves its place again once it has come to rest. Its place is the middle of the last third; `known` says which readings count
    for having come. None if it was not read often enough, or never came."""
    if len(track) < FEW: return None
    last = [place for _, place in track[-(len(track) // 3):]]
    rest = [statistics.median(axis) for axis in zip(*last)]
    off = [math.dist(place, rest) for _, place in track]
    came = next((i for i, one in enumerate(off) if one <= most and (known is None or known[i])), None)
    if came is None: return None
    out = [i for i in range(came, len(off)) if off[i] > most]
    return {"most": round(max(off[came:]), 4), "readings": len(out), "of": len(off) - came, "at": [track[i][0] for i in out[:8]]}


def points(rest, bare):
    """The glove's own pixels: what differs from the picture without the hand. At most 2,000 of them."""
    high, wide = rest.shape
    top, bottom, left, right = (round(part * size) for part, size in zip(AROUND, (high, high, wide, wide)))
    found = np.zeros(rest.shape, bool)
    top, left, bottom, right = max(top, REACH), max(left, REACH), min(bottom, high - REACH), min(right, wide - REACH)
    found[top:bottom, left:right] = abs(rest - bare)[top:bottom, left:right] > GLOVE
    y, x = np.nonzero(found)
    if len(y) < MANY: return None
    thin = slice(None, None, -(-len(y) // 2000))
    return y[thin], x[thin], rest[y[thin], x[thin]]


def moved(now, glove):
    """((pixels to the right, pixels down), how unlike the glove is there in grey levels)."""
    y, x, was = glove
    unlike = lambda right, down: (float(abs(now[y + down, x + right] - was).mean()), right, down)
    _, right, down = min(unlike(a, b) for a in range(-REACH, REACH + 1, 4) for b in range(-REACH, REACH + 1, 4))
    near = lambda at: range(max(at - 3, -REACH), min(at + 3, REACH) + 1)
    least, right, down = min(unlike(a, b) for a in near(right) for b in near(down))
    return (right, down), least


def shown(pictures, bare):
    """What `aside` says of these pictures, and in how many of them the glove looks like no whole one (`torn`): doubled, or in pieces."""
    if (glove := points(pictures[-1], bare)) is None: return None
    seen = [moved(one, glove) for one in pictures]
    usual = statistics.median(unlike for _, unlike in seen[-(len(seen) // 3):-1])
    row = aside([(i, place) for i, (place, _) in enumerate(seen)], PIXELS, [unlike <= 1.5 * usual + 2 for _, unlike in seen])
    return row and row | {"torn": sum(unlike > 2 * usual + 4 for _, unlike in seen[-row["of"]:]), "way": [place for place, _ in seen]}


def whose(row):
    """Who moved the glove first in this stop, or None if nobody did."""
    for name, who in (("solved", "arms"), ("written", "arms"), ("drawn", "eyes"), *((side, "pictures") for side in SIDES)):
        if (row[name] or {}).get("readings"): return who


def run(stage):
    rows, status = {}, lambda: stage.ask("vr", "status")
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    asked, stops = one_eye_pops.ways(os.environ.get("DS2VR_TRIAL_WAYS", WAYS)), int(os.environ.get("DS2VR_TRIAL_STOPS", STOPS))
    usual = starts(stage, {key for _, settings in asked for key in settings})
    count = lambda: {key: value for key, value in status().items() if key in ("pairs", "one_eye_single", "one_eye_both", "own_beyond", "own_stood", "xr_failures")}

    def grey(name):
        return {side: [(path, np.asarray(Image.open(path).convert("L"), np.float32)) for path in sorted(stage.folder.glob(f"{name}_f*_{side}.png"))] for side in SIDES}

    def without(name):
        """The same view without the right hand."""
        stage.sim("grip r 0", AWAY), stage.pause(1), collect(stage, name, order(stage, name, 3, SIZE), 3)
        return {side: found[-1][1] for side, found in grey(name).items()}

    def views(after):
        found = []
        for _ in range(3):  # 64 at most in an answer
            said = stage.ask("path", "marks", str(after))
            if not said.get("frames"): break
            found += zip(said["frames"], said["marks"])
            after = said["frames"][-1][0]
        return found

    def stop(name, at, bare):
        stage.sim(f"hand r to grip {BEFORE} 400"), stage.pause(.5), stage.sim("grip r 1"), stage.pause(.4)  # closed there, where nothing is to be taken
        before, after, failures = count(), stage.ask("path", "marks", "latest")["count"], stage.state()["captureFailures"]
        tag, arms = None, []
        stage.sim_sample(f"hand r to grip {AFTER} {MS}")  # the simulator's own even sweep: poses sent one by one come in steps
        began = stage.clock()
        while (t := stage.clock() - began) < READ:
            if not tag and t >= at:
                tag = f"{stage.folder.name}-{name}"
                stage.sim_sample("capture size {} {}".format(*SIZE), f"capture tag {tag}", f"capture next {FRAMES}")
            arms.append(stage.ask("arms")), stage.pause(.02)
        seen, now = views(after), count()
        collect(stage, name, (tag, failures), FRAMES)
        tracks, found, stay = places(arms, seen), grey(name), set()
        (stage.folder / f"{name}.json").write_text(json.dumps(tracks), encoding="utf-8")
        row = {what: aside(track, METRES) for what, track in tracks.items()} | {side: shown([one for _, one in found[side]], bare[side]) for side in SIDES}
        for side in SIDES:  # the pictures around what went aside stay for the eye, or the last one
            at_fault = (row[side] or {}).get("at") or [FRAMES - 1]
            stay |= {path.name.rsplit("_", 1)[0] for i, (path, _) in enumerate(found[side]) if at_fault[0] - 3 <= i <= at_fault[-1] + 3}
        for path in stage.folder.glob(f"{name}_f*"):
            if path.stem.removesuffix("_left").removesuffix("_right") not in stay: path.unlink()
        posed = [one.get("sampled", 0) - one.get("posed", 0) for one in (arms[0], arms[-1])]
        rows[name] = row | {"whose": whose(row), "not_posed": posed[1] - posed[0]} | {key: now.get(key, 0) - before.get(key, 0) for key in now}
        stage.note(stops=rows)

    stage.sim(*LENS, *STAND), stage.pause(1)
    try:
        if not stage.ask("set", "picture.form", "2").get("ok"): stage.unknown("this build has no forms of the picture")
        stage.pause(8), stage.ask("path", "start")
        for visit in range(1, VISITS + 1):
            for name, settings in asked if visit % 2 else asked[::-1]:
                for key, value in (usual | settings).items():
                    if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
                stage.pause(2.5)
                bare = without(f"{name}_{visit}bare")
                for number in range(stops): stop(f"{name}_{visit}{number:02}", ASKED[number % 2], bare)
    finally:
        for key, value in usual.items(): stage.ask("set", key, value)
        stage.ask("path", "stop"), stage.ask("set", "picture.form", FIRST), stage.sim("fov profile"), stage.neutral()
    total = {name: dict(collections.Counter(row["whose"] or "nobody" for stem, row in rows.items() if stem.rsplit("_", 1)[0] == name)) for name, _ in asked}
    torn = {name: sum((row[side] or {}).get("torn", 0) for stem, row in rows.items() if stem.rsplit("_", 1)[0] == name for side in SIDES) for name, _ in asked}
    stage.note(whose=total, torn=torn)
    for what in ("solved", "drawn", *SIDES):
        if (read := sum(row[what] is not None for row in rows.values())) < .7 * len(rows): stage.unknown(f"the glove was read in {read} of {len(rows)} stops only: {what}")
    stage.expect(not any(row.get("xr_failures") for row in rows.values()), "no frame of the headset failed")
    stage.expect(any(row.get("one_eye_single") for row in rows.values()), "one eye was drawn alone")
    stage.expect(all(set(found) == {"nobody"} for found in total.values()), f"the glove stays where the hand stopped, or this moved it first: {total}")
