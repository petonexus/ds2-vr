"""What lab/trials/oneeyechange.py does. The pictures are compared afterwards: this says only that each was made in the kind of pair that it is named for."""
import math
import os

import picture_forms
from one_eye_share import collect, order, starts
from picture_forms import FIRST, HIS, LENS

VISITS, GROWS = 2, 75  # and seconds at most until the lone eye is as large as the mod draws it (DS2VR_TRIAL_SHARE=auto)
TO_BOTH = (.1, .2, .4, 1.5, 4.5)  # seconds after the hand begins. After three each eye had a field of its own again, which showed
TO_ONE = (.2, .5, .8, 1.5)        # after it stops: 200 ms of it still hold, and four pairs more
HAND = (.12, 1.2, -.42)           # a little below what the eyes see, where it counts as in view (kNear of src/ds2/one_eye.cpp)
REACH, FAST = .08, 14             # metres to each side and radians a second: over one metre a second at the fastest, and half of one counts
COUNTS = ("pairs", "one_eye_single", "one_eye_both", "one_eye_skipped", "one_eye_larger_anew", "own_gaps", "own_no_motion", "xr_failures")


def run(stage):
    percent, rows, status = os.environ.get("DS2VR_TRIAL_SHARE", "80"), {}, lambda: stage.ask("vr", "status")
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")

    def hand(t):
        x, y, z = HAND
        stage.sim_sample(f"hand r grip pose {x + REACH * math.sin(FAST * t):.4f} {y} {z} 0 0 0")

    def picture(name, waves, still, at):
        """`waves` seconds of the quick hand, `still` ones without, and three refreshes `at` seconds after the last change."""
        before, began, tag = status(), stage.clock(), None
        while (t := stage.clock() - began) < waves + still + .15:
            if t < waves: hand(t)
            if tag is None and t >= (waves if still else 0) + at: tag = order(stage, name, 3, HIS)
            stage.pause(.01)
        after, took = status(), stage.clock() - began
        collect(stage, name, tag or order(stage, name, 3, HIS), 3)  # (a word to the simulator can take longer than what was left)
        rows[name] = {key: after.get(key, 0) - before.get(key, 0) for key in COUNTS} | {
            "why": after.get("one_eye_why"), "middle": after.get("own_middle"), "card": after.get("card_busy_percent"), "per_s": round((after["pairs"] - before["pairs"]) / max(took, .1), 1),
            "percent": after.get("eye_percent"), "wide": after.get("one_eye_wide"), "late": (after.get("eye_share") or {}).get("late")}
        stage.note(visits=rows)

    def grow(turn):
        """The mod finds by itself how large it draws the lone eye: it goes up by a step each three seconds."""
        began = stage.clock()
        while stage.clock() - began < GROWS and (status().get("eye_share") or {}).get("percent", 0) < 99: stage.pause(1)  # (since R40 an eye grows in width first, which eye_percent does not tell)
        now = status()
        rows[f"grown_{turn}"] = {"seconds": round(stage.clock() - began), **{key: now.get(key) for key in ("eye_percent", "one_eye_wide", "eye_share", "card_busy_percent", "game_memory", "picture_whole")}}
        stage.note(visits=rows)

    stage.sim(*LENS), stage.head(), stage.pause(2)
    single = starts(stage, {"own.single"})["own.single"]
    try:
        stage.ask("set", "own.single", "1")  # this comparison needs the change of kind for a quick hand
        for turn in range(1, VISITS + 1):
            for form in ("0", "2"):
                if not (stage.ask("set", "picture.form", form).get("ok") and stage.ask("vr", "share", percent).get("ok")): stage.unknown("this build has no forms of the picture")
                hand(0), stage.pause(6)
                if percent == "auto" and form == "2": grow(turn)
                picture(f"form{form}rest_{turn}", 0, .5, .1)
            for at in TO_BOTH: stage.pause(1.5), picture(f"form2both{at:g}_{turn}".replace(".", "p"), at + .2, 0, at)
            for at in TO_ONE: stage.pause(1.5), picture(f"form2one{at:g}_{turn}".replace(".", "p"), 1, at + .1, at)
            stage.pause(1.5), picture(f"form2late_{turn}", 4.5, .9, .8)  # after a quick hand of over three seconds
    finally:
        stage.ask("set", "own.single", single)
        stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.sim("fov profile"), stage.neutral()
    for turn in range(1, VISITS + 1):
        rest = rows[f"form2rest_{turn}"]  # after a pair that could not be made whole, as in a stop of the game, four have both eyes (kFirst of src/ds2/one_eye.cpp)
        stage.expect(rest["one_eye_both"] <= 4 * rest["one_eye_skipped"] <= 4, "a hand that rests leaves one eye")
        stage.expect(rows[f"form2both1p5_{turn}"]["one_eye_both"] > rows[f"form2both1p5_{turn}"]["one_eye_single"], "a quick one asks for both")
    stage.expect(not any(row.get("xr_failures") for row in rows.values()), "nothing failed")
