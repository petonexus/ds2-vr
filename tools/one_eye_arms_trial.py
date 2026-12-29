"""What lab/trials/oneeyearms.py does and writes down: a walk with the arms hanging, drawn with one eye, against both; then the
change from one kind to the other, asked for and as the hands come up, and a headset that stands still for a moment."""
import json
import re
import shutil

from card_time import CardTime, spent
from one_eye_share import single_view, starts

DOWN = {"left": (-.28, .8, .05, 0, 0, 0), "right": (.28, .8, .05, 0, 0, 0)}
UP = ("hand l to grip -0.17 1.5 -0.42 0 70 0 500", "hand r to grip 0.17 1.5 -0.42 0 70 0 500")  # in half a second, as he would
COUNTS = ("pairs", "own_made", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped", "xr_failures", "frames_repeated")
LAST = ("state", "one_eye_why", "one_eye_arms_cm", "one_eye_card_us", "eye_width", "eye_height", "render_scale_percent")
WALK = 3  # seconds of each measured walk
MANY = 32  # refreshes in a row at half size: the simulator takes no more at once, and of the full size only nine
STILL = .2  # seconds without a refresh: a head older than 0.15 s gives a pair without a head of its own


def run(stage):
    meter, rows, bursts, game = CardTime(), {}, {}, stage.state().get("pid")
    status = lambda: stage.ask("vr", "status")

    def counted(before, now):
        return {key: now.get(key, 0) - before.get(key, 0) for key in COUNTS} | {key: now.get(key) for key in LAST}

    def walk(name, single):
        """The card's time for a pair in the middle of a walk. Nothing is sent to the simulator meanwhile."""
        stage.ask("set", "own.single", str(single)), stage.hands(**DOWN), stage.stick(0, 1), stage.pause(1.5)
        first, a, began = status(), meter.read(), stage.clock()
        stage.pause(WALK)
        last, b, took = status(), meter.read(), stage.clock() - began
        stage.stick(0, 0), stage.pause(.6)
        row = counted(first, last)
        card = sum(ms for (pid, _, engine), ms in spent(a, b).items() if pid == game and engine == "3D")
        rows[name] = row | {"per_s": round(row["pairs"] / took, 1), "card_ms": round(card / max(1, row["pairs"]), 2)}
        stage.note(rows=rows)

    def burst(name, count=8, then=None):
        """Every frame the headset gets, in a row, at its full size, or at half of it when they are MANY.
        `then` is done while they are taken."""
        view, capture = stage.state()["recommendedViews"][0], stage.sim_folder / "capture"
        tag, failures, before = f"{stage.folder.name}-{name}", stage.state()["captureFailures"], status()
        part = 2 if count == MANY else 1
        stage.sim(f"capture size {view['width'] // part} {view['height'] // part}", f"capture tag {tag}", f"capture next {count}")
        if then: then()
        shown = []
        for stem in stage.arrived(capture, tag, failures, count)[0]:
            shown.append(json.loads((capture / (stem + ".json")).read_text(encoding="utf-8"))["displayTimeNs"] / 1e6)
            number = re.search(r"_f([0-9]+)$", stem)[1]
            for end in ("_left.png", "_right.png", ".json"): shutil.move(capture / (stem + end), stage.folder / f"{name}_f{number}{end}")
            (capture / (stem + "_sbs.png")).unlink(missing_ok=True)
        stage.pause(.3)
        shown.sort()
        bursts[name] = counted(before, status()) | {"longest_ms": round(max(b - a for a, b in zip(shown, shown[1:])))}
        stage.note(bursts=bursts)

    def change(name, single):
        """Asked for in the middle of a walk: the eyes change their field with it, and the game chooses its far ground again."""
        stage.stick(0, 1), stage.pause(1)
        burst(name, MANY, then=lambda: (stage.ask("set", "own.single", str(single)), stage.pause(1), stage.stick(0, 0)))

    def hold():
        """The headset's thread stands still, as a busy machine makes it."""
        stage.sim("pace step")
        try: stage.pause(STILL)
        finally: stage.sim("pace free")

    if not single_view(stage): stage.unknown("this opening draws both eyes")
    initial = starts(stage, {"own.single"})["own.single"]
    stage.head(), stage.hands(**DOWN)
    for _ in range(30):  # its programs come first
        stage.pause(1)
        if status().get("one_eye_made", 0) > 30: break
    try:
        for number, single in enumerate((0, 1, 1, 0)): walk(f"{'one' if single else 'pair'} {number}", single)
        stage.ask("set", "own.single", "1"), stage.pause(1)
        stage.stick(0, 1), burst("first"), stage.pause(.8), burst("later", MANY), stage.pause(.5), burst("still", MANY, then=hold)
        stage.stick(0, 0), change("narrow", 0), change("wide", 1)
        stage.stick(0, 1), stage.pause(1), stage.sim(*UP), stage.pause(.1), burst("up", MANY)  # they come into view after a third of a second
        burst("up_near"), stage.stick(0, 0), stage.hands(), stage.pause(.5)
        stage.stick(0, 1), stage.pause(1), stage.hands(**DOWN), stage.pause(.3), burst("down", MANY)
    finally:
        stage.ask("set", "own.single", initial), stage.neutral()
    stage.expect(all(row["state"] == "eyes" and not row["xr_failures"] for row in rows.values()), "the view stayed up")
    stage.expect(all(row["one_eye_single"] > .9 * row["pairs"] for name, row in rows.items() if "one" in name), "a walk with hanging arms is drawn with one eye")
    stage.expect(bursts["up"]["one_eye_both"] > bursts["up"]["one_eye_single"], "both eyes are drawn once the hands come up")
