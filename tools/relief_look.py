"""What lab/trials/relieflook.py does: One eye with `own.relief 1` (core/relief.h). First the pace: both eyes while they fit, one when they do not, and both
again after it, with few changes. Both are too much for the card here only at 104 refreshes a second with all of an eye's pixels: a pair has 28.8 ms
then and took 31.5 to 32.5 with the larger DLSS (MEASURED in open-ground, S124, trial 7), and one eye took 21.3.
At 90 both only just fit there: 30 pairs a second, none late, but 28.0 ms of the card by Windows' count (MEASURED, S020, trial 2). So both stay, but
they do not come back by themselves, for that asks for 26.7 or less (kRoom). At 80 refreshes a pair has 37.5 ms, and there they have to.
Then how a change looks: the switch turned off and on, his head at rest, is the same change at a moment that is known, so every refresh around it is kept."""
import numpy as np
from PIL import Image

from one_eye_glitches import KEPT, SUN, SUNNY, suns
from one_eye_share import burst, collect, order, starts, weighed, whys
from picture_forms import FIRST, HIS, LENS

FITS = "both eyes keep the pace"        # the reason that the mod counts (src/ds2/one_eye.cpp)
USUAL, SHORT, ROOMY = ("90", "80"), ("104", "100"), ("80", "80")  # refreshes a second, and the part of each side that is drawn
GOES, BACK, HOLDS = 12, 20, 22          # seconds in which one eye has to come, in which both have to be back, and for which the way back has to hold (kHeld)
LOOK = 30, 5                            # yaw and pitch in open-ground: cliffs, stony ground and grass
EDGE = 6                                # refreshes at each end of a row that show a kind by itself: two pairs


def pictures(paths):
    """The reader can count a capture without decoding it. Close it before the next one."""
    for path in paths:
        with Image.open(path) as image:
            yield image


def sharpness(pictures):
    """For each picture, the mean step from pixel to pixel in its middle."""
    found = []
    for one in pictures:
        gray = np.asarray(one.convert("L"), dtype=np.float32)
        gray = gray[len(gray) // 4:-(len(gray) // 4) or None, gray.shape[1] // 4:-(gray.shape[1] // 4) or None]
        found.append(float(np.abs(np.diff(gray, axis=1)).mean() + np.abs(np.diff(gray, axis=0)).mean()))
    return found


def kept(row):
    """What is left at the worst refresh around the change, of the least that either kind shows by itself."""
    ends = min(*row[:EDGE], *row[-EDGE:])
    return round(min(row) / ends, 3) if ends > 0 else 0


def run(stage):
    rows, status = {}, lambda: stage.ask("vr", "status")
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    was, low, half = starts(stage, ("own.relief", "own.single")), (HIS[0] // 4, HIS[1] // 4), (HIS[0] // 2, HIS[1] // 2)

    def relief(on):
        if not stage.ask("set", "own.relief", str(on)).get("ok"): stage.unknown("this build has no own.relief")

    def card(refresh, share): stage.sim(f"refresh {refresh}"), stage.ask("vr", "share", share)

    def held(name, seconds):
        seen, cost = weighed(stage, status, seconds)
        first, last = seen[0], seen[-1]
        rows[name] = cost | {key: last.get(key, 0) - first.get(key, 0) for key in ("pairs", "one_eye_single", "one_eye_both", "one_eye_reliefs", "one_eye_skipped", "xr_failures")} | {
            "whys": whys(first, last), "percent": last.get("eye_percent"), "busy": last.get("card_busy_percent"), "memory": last.get("game_memory")}
        stage.note(rows=rows)
        return rows[name]

    def comes(name, changes, most):
        """The seconds until the pace has changed the count of eyes as often as this since the start, or nothing."""
        began = stage.clock()
        while (took := stage.clock() - began) < most:
            if status().get("one_eye_reliefs", 0) - start >= changes: return [rows.update({name: round(took, 1)}), took][1]
            stage.pause(.1)
        rows[name] = None

    def change(name, on, count, size, judge):
        relief(1 - on), stage.pause(3)
        tag = order(stage, name, count, size)
        relief(on), collect(stage, name, tag, count)
        def frames(side):
            paths = sorted(stage.folder.glob(f"{name}_f*_{side}.png"), key=lambda path: int(path.stem.split("_f")[1].split("_")[0]))
            return judge(pictures(paths))
        found = {side: frames(side) for side in ("left", "right")}
        rows[name] = {side: {"kept": kept(row), "row": [round(one, 2) for one in row]} for side, row in found.items()}
        stage.note(rows=rows)

    try:
        stage.sim(*LENS), stage.head(*LOOK), stage.hands((-.3, .8, .1, 0, 0, 0), (.3, .8, .1, 0, 0, 0)), card(*USUAL), relief(1)
        if not stage.ask("set", "picture.form", "2").get("ok"): stage.unknown("this build has no forms of the picture")
        stage.ask("set", "own.single", "2"), stage.pause(8)  # 2: in open-ground he stands on the board, and a ride, like rain, asks for both eyes by itself
        start = status().get("one_eye_reliefs", 0)
        fits = held("fits", 8)
        stage.expect(fits["one_eye_both"] > .95 * fits["pairs"] and fits["whys"].get(FITS, 0) > .95 * fits["pairs"], f"both eyes are drawn while they fit: {fits['whys']}")
        card(*SHORT)
        if comes("goes_s", 1, GOES) is None: late = held("late", 4); stage.unknown(f"the card had time for both also with {SHORT}: {late['card_ms']} ms a pair, {late['late']} of {late['of']} late")
        stage.pause(1)
        short = held("one", 12)
        stage.expect(short["one_eye_single"] > .95 * short["pairs"] and not short["one_eye_reliefs"], f"one eye is drawn while both are too much, without a change: {short['one_eye_single']} of {short['pairs']}")
        card(*USUAL), stage.pause(3)
        held("just", 8)  # nothing is asked of it: what one eye costs here says whether both have room
        card(*ROOMY)
        if (came := comes("back_s", 2, BACK)) is None: held("waits", 4)
        stage.expect(came is not None, f"both are back within {BACK} s once they fit with room: {rows.get('waits')}")
        card(*USUAL)
        back = held("back", HOLDS)
        stage.expect(back["one_eye_both"] > .95 * back["pairs"] and not back["one_eye_reliefs"], "and stay, also where they only just fit")
        stage.expect(min(fits["per_s"], back["per_s"]) >= 29.5, f"30 pairs a second with both: {fits['per_s']}, {back['per_s']}")
        for on, name in (0, "ground_one"), (1, "ground_both"): change(name, on, 24, half, sharpness)
        for yaw, pitch in SUNNY:
            stage.head(yaw, pitch), stage.pause(3), burst(stage, what := f"sun_y{yaw}p{pitch}", 1, size=low)
            paths = [next(stage.folder.glob(f"{what}_f*_{side}.png")) for side in ("left", "right")]
            if min(suns(pictures([path]))[0] for path in paths) < SUN: continue
            for on, name in (0, "sun_one"), (1, "sun_both"): change(name, on, 32, low, suns)
            break
    finally:
        [stage.ask("set", name, value) for name, value in was.items()], stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.sim("refresh 90", "fov profile"), stage.neutral()
    stage.note(rows=rows)
    dips = {f"{name} {side}": rows[name][side]["kept"] for name in ("ground_one", "ground_both", "sun_one", "sun_both") if name in rows for side in ("left", "right")}
    stage.expect(min(dips.values()) >= KEPT, f"at no change the sun or the ground lose a fifth in any refresh: {dips}")
    stage.expect(not any(isinstance(row, dict) and row.get("xr_failures") for row in rows.values()), "nothing failed")
    if "sun_one" not in rows: stage.unknown(f"the rest passed, but the sun was not in view: nowhere in {SUNNY}")
