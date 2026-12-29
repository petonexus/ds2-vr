"""What lab/trials/pictureforms.py does: changes the form of the picture (ds2/picture_form.h) while the game runs, and keeps the same view in each."""
import functools
import os

from PIL import Image, ImageStat

from one_eye_share import burst
from versus import Versus

FORMS = {"today": 0, "sharp": 4, "whole": 3, "one_eye": 2}
CHANGES, VISITS, CLIMB = 20, 2, 40
HIS = (2688, 2880)  # what his headset asks for at its highest: the simulator asks for less, and pixels beyond that would not be seen
# Degrees left, right, up and down in his headset. Its two eyes need a common field 24 % wider than each of their own, the simulator's 18 %.
LENS = ("fov eye l -54 40 44 -55", "fov eye r -40 54 44 -55")
FIRST = "4"  # the form that every opening starts in (kFirstForm of ds2/picture_form.h)
KEYS = ("picture_form", "pairs_per_second", "eye_percent", "card_busy_percent", "own_middle", "own_card_us", "one_eye_why", "game_memory", "image_width")
COUNTS = ("pairs", "own_made", "own_gaps", "own_middles", "one_eye_single", "one_eye_both", "one_eye_skipped", "own_guides_refused", "xr_failures", "frames_repeated")


def as_he_sees(trial):
    """With the sharpness filter at 0, as Marco plays and as every opening has it: `panel set` may have left another, which would change every number of sharpness."""
    @functools.wraps(trial)
    def with_none(stage, *args, **kwargs):
        was = stage.ask("panel").get("fit", {}).get("sharpness_percent", 0)
        if stage.ask("panel", "set", "sharpness_percent", "0").get("fit", {}).get("sharpness_percent", 0): stage.unknown("the sharpness filter cannot be set to 0")
        try: return trial(stage, *args, **kwargs)
        finally: stage.ask("panel", "set", "sharpness_percent", str(was))
    return with_none


def run(stage):
    """Twenty changes with the first refreshes of each, and as long without any. Then the same view at full size: one eye, today, one eye,
    today. What the memory did is judged last, so that a run that fails there still has the pictures."""
    status, rows, changes = lambda: stage.ask("vr", "status"), {}, []

    def memory(seconds=0):
        """What the game has on the card, the middle one of a reading a second: it swings while the scene comes in."""
        read = lambda: (status().get("game_memory") or {}).get("used_mb") or 0
        seen = [read()]
        for _ in range(seconds): stage.pause(1), seen.append(read())
        return sorted(seen)[len(seen) // 2]

    def light(name):
        return [round(ImageStat.Stat(Image.open(path).convert("L")).mean[0], 1) for path in sorted(stage.folder.glob(f"{name}_f*.png"))]

    def change(form, seconds=20):
        """To the first pair that only the new form has. The seconds it took."""
        before, began = status(), stage.clock()
        if not stage.ask("set", "picture.form", str(FORMS[form])).get("ok"): stage.unknown("this build has no forms of the picture")
        key = "one_eye_single" if form == "one_eye" else "own_middles"
        stage.until(f"the picture in the form {form}", lambda: (now := status()).get("picture_form") == form and now.get(key, 0) > before.get(key, 0) + 3, seconds)
        return round(stage.clock() - began, 2)

    def visit(name, form, wait):
        change(form), stage.pause(wait)
        before, began = status(), stage.clock()
        stage.pause(5)
        after, took = status(), stage.clock() - began
        rows[name] = {key: after.get(key) for key in KEYS} | {key: after.get(key, 0) - before.get(key, 0) for key in COUNTS} | {"per_s": round((after["pairs"] - before["pairs"]) / took, 1)}
        stage.note(visits=rows)
        for _ in range(2): burst(stage, name, 3, size=HIS)  # (six at once of that size are more than the simulator takes)

    first = status()
    if not first.get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.head(), stage.pause(3)
    try:
        stage.expect(first.get("picture_form") == "sharp", "a game opens with the crisper middle")
        visit("today_0", "today", 1)
        usual, faults = sum(light("today_0")) / 12, {key: status().get(key, 0) for key in ("xr_failures", "one_eye_skipped")}
        # What each form makes once is there from now on. The first way back is kept: on 24 December rock flashed blue in it.
        change("one_eye"), stage.pause(2), change("today"), burst(stage, "first_back", 4, part=4), burst(stage, "first_back", 4, part=4)
        stage.ask("vr", "share", "80")  # one eye goes up from there by itself, and each new size takes memory once
        held, began = {"start": memory(9)}, stage.clock()
        for turn in range(CHANGES):
            form = "today" if turn % 2 else "one_eye"
            took = change(form)
            burst(stage, f"change_{turn:02}", 4, part=4)
            seen = light(f"change_{turn:02}")
            changes.append({"to": form, "seconds": took, "light": seen, "memory": memory()})
            stage.note(changes=changes)
            stage.expect(all(.6 * usual < one < 1.6 * usual for one in seen), f"no black picture after change {turn + 1}: {seen}, usually {usual:.0f}")
            stage.pause(.2 if turn % 4 < 2 else 1.5)
        now, took = status(), stage.clock() - began
        stage.expect(all(now.get(key, 0) == was for key, was in faults.items()), "nothing failed in twenty changes")
        stage.pause(4)
        held["changed"] = memory(9)
        stage.pause(min(took, 60)), stage.note(memory=held)
        held["rested"] = memory(9)
        stage.note(memory=held)
        stage.ask("vr", "share", "auto"), change("one_eye"), stage.pause(CLIMB)  # its size goes up a step every three seconds
        for turn in range(1, VISITS + 1):
            visit(f"one_eye_{turn}", "one_eye", 4)
            visit(f"today_{turn}", "today", 4)
    finally:
        stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.neutral()
    held["climbed"] = memory(9)
    stage.note(memory=held)
    one, today = rows["one_eye_1"], rows["today_1"]
    stage.expect(one["one_eye_single"] > .9 * one["pairs"] and not today["one_eye_single"], "one eye is drawn in its form alone")
    stage.expect(min(today["own_middles"], one["own_middles"]) > 0, "and a larger DLSS adds its detail in both")
    stage.expect(all(row["per_s"] >= 29 for row in rows.values()), "30 pairs a second in both: " + ", ".join(f"{name} {row['per_s']}" for name, row in rows.items()))
    grew, alone = held["changed"] - held["start"], held["rested"] - held["changed"]
    stage.expect(grew <= max(alone, 0) + 100, f"the card's memory comes back: {grew:+} MB over twenty changes, {alone:+} MB over as long without any")


def as_before(stage):
    """Whether the picture of an opening is that of another build, DS2VR_TRIAL_DLL, such as main's: the same view of both at full size, there and back."""
    mine, rows = str(stage.dll), {}
    status, other = lambda: stage.ask("vr", "status"), Versus(stage)
    other.watch.stop()
    for number, (name, dll) in enumerate((("new", None), ("old", os.environ["DS2VR_TRIAL_DLL"]), ("new", mine), ("old", os.environ["DS2VR_TRIAL_DLL"]))):
        if dll: other.load(dll), other.warm()
        stage.head(), stage.pause(8)
        before, began = status(), stage.clock()
        stage.pause(5)
        after = status()
        rows[f"{name}_{number}"] = {key: after.get(key) for key in KEYS} | {"per_s": round((after["pairs"] - before["pairs"]) / (stage.clock() - began), 1)}
        stage.note(visits=rows)
        for _ in range(2): burst(stage, f"{name}_{number}", 3, size=HIS)
    stage.expect(all(row["own_middle"] == "made" and row["per_s"] >= 29 for row in rows.values()), "both builds make their middles, at 30 pairs a second")


def by_hand(stage):
    """What the panel's "Compare picture" does, with the laser and the buttons alone, and what the headset shows of the strip. Then the same
    strip under the render scale."""
    panel, form = (lambda *words: stage.ask("panel", *words)), (lambda: stage.ask("vr", "status").get("picture_form"))
    scale = lambda: panel()["fit"]["render_scale_percent"]

    def wait(what, test, seconds=5): stage.expect(stage.until(what, test, seconds), what)

    def click(name, what, test):
        def aimed():  # an item may move as it fades in
            found = panel("where", name)
            at = found.get("at")
            if at: stage.point(at)
            return at and panel().get("hovered") == found.get("name", name)
        wait(f"the right ray hovers {name}", aimed)
        stage.sim("trigger r 1"), stage.pause(.2), stage.sim("trigger r 0"), wait(what, test)

    def lean(way):  # one step for each time that the stick goes out
        stage.stick(way, 0, side="r"), stage.pause(.25), stage.stick(0, 0, side="r")

    if not stage.ask("vr", "status").get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.head()
    was = scale()
    try:
        stage.press("menu")
        wait("a short press opens the panel", lambda: panel().get("open"))
        if panel().get("tab") != "settings": click("tab.settings", "the settings show", lambda: panel().get("tab") == "settings")
        click("group.4", "the group that compares pictures shows", lambda: panel("where", "compare.start").get("at"))
        stage.pause(.6), stage.look("group", full=True)
        click("compare.start", "the panel is the strip", lambda: panel().get("comparing"))
        stage.hands(), stage.pause(.6), stage.look("strip_sharp", full=True)
        stage.expect(form() == "sharp", "it begins with the form that the game opened in")
        lean(1), wait("the stick to the right goes to the larger eyes", lambda: form() == "whole")
        stage.pause(2), stage.look("strip_whole", full=True)
        lean(1), wait("and once more to one eye", lambda: form() == "one_eye")
        stage.look("strip_changing", full=True), stage.pause(2), stage.look("strip_one_eye", full=True)
        stage.press("a"), stage.pause(1), stage.look("strip_best", full=True)
        lean(-1), wait("the stick to the left goes back", lambda: form() == "whole")
        lean(-1), wait("and once more to the sharper middle", lambda: form() == "sharp")
        stage.expect(panel().get("comparing"), "the strip stays while the forms change")
        stage.press("b"), wait("B gives the panel back", lambda: panel().get("open") and not panel().get("comparing"))
        stage.pause(.6)  # that B is still down for a quarter of a second, and a second one would be the same press
        click("group.3", "the group with the render scale shows", lambda: panel("where", "setting.6.more").get("at"))
        click("setting.6.more", "a click on the render scale takes a step and leaves the strip", lambda: panel().get("comparing") and scale() == was + 5)
        stage.hands(), stage.pause(2), stage.look("strip_scale", full=True)
        lean(-1), wait("the stick to the left takes the step back", lambda: scale() == was)
        stage.press("b"), wait("B gives the panel back from there too", lambda: panel().get("open") and not panel().get("comparing"))
        stage.pause(.6), stage.look("rows", full=True)
        stage.press("b"), wait("and once more closes it", lambda: not panel().get("open"))
        stage.expect(form() == "sharp", "and the picture stays as he left it")
    finally:
        panel("close"), panel("set", "render_scale_percent", str(was)), stage.ask("set", "picture.form", "2"), stage.ask("set", "picture.form", FIRST), stage.neutral()
