"""What lab/trials/oneeye.py does and writes down."""
import math
import os
import re
import shutil

from card_time import CardTime, spent
from one_eye_share import single_view, starts
from versus import Versus

COUNTS = ("frames", "pairs", "own_made", "own_plain", "own_no_motion", "own_gaps", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped",
          "xr_failures", "frames_repeated")
LAST = ("state", "one_eye_why", "one_eye_card_us", "own_card_us", "own_middle", "eye_width", "eye_height", "render_scale_percent", "game_memory")


def run(stage, walks=False):
    """Open the game with DS2VR_OWN_FRAMES=1 and DS2VR_ONE_EYE=1. `motorcycle` and the slopes start on foot, `open-ground` on the board.
    `walks`: eight refreshes in a row standing, then of the walk with both eyes, with one, and as he gets it.
    An opening without the option walks four times as it is, eight refreshes in a row of each; with DS2VR_TRIAL_DLL=<ds2vr_mod.dll> another
    build walks, such as main's."""
    if not walks and os.environ.get("DS2VR_TRIAL_PART") == "activation":
        import one_eye_activation
        return one_eye_activation.run(stage)
    if not walks and os.environ.get("DS2VR_TRIAL_PART") == "steady":
        import one_eye_steady
        return one_eye_steady.run(stage)
    if not walks and os.environ.get("DS2VR_TRIAL_PART") == "fight":
        import eye_fight
        return eye_fight.run(stage)
    meter, rows, game = CardTime(), {}, stage.state().get("pid")
    status = lambda: stage.ask("vr", "status")

    riding = os.environ.get("DS2VR_TRIAL_RIDING") == "1"  # one eye in a vehicle and on the board too

    def way(single):
        stage.ask("set", "own.single", str(2 if riding and single == 1 else single)), stage.pause(1)

    def move(kind, t):
        if kind == "hands": return tuple(f"hand {s} grip pose {d * (.28 * math.sin(5 * t) - .12)} {1.42 + d * .1 * math.cos(5 * t)} -0.4 {10 * d} 20 0" for s, d in (("l", 1), ("r", -1)))
        return (f"head pose 0 1.7 0 {35 * math.sin(math.tau * .3 * t) if kind == 'look' else 0} 0 0",)

    def part(name, kind, seconds=4):
        stage.stick(0, kind == "walk"), stage.stick(.5 * (kind == "turn"), 0, side="r"), stage.pause(.5)
        first, a, began = status(), meter.read(), stage.clock()
        while (t := stage.clock() - began) < seconds: stage.sim_sample(*move(kind, t)), stage.pause(.02)
        last, b, took = status(), meter.read(), stage.clock() - began
        row = {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS} | {key: last.get(key) for key in LAST}
        card = sum(ms for (pid, _, engine), ms in spent(a, b).items() if pid == game and engine == "3D")
        rows[name] = row | {"per_s": round(row["pairs"] / took, 1), "card_ms": round(card / max(1, row["pairs"]), 2)}
        stage.note(rows=rows)

    def burst(name, count=8):
        """Every frame the headset gets, in a row, at its full size."""
        view, capture = stage.state()["recommendedViews"][0], stage.sim_folder / "capture"
        tag, failures = f"{stage.folder.name}-{name}", stage.state()["captureFailures"]
        stage.sim(f"capture size {view['width']} {view['height']}", f"capture tag {tag}", f"capture next {count}")
        for stem in stage.arrived(capture, tag, failures, count)[0]:
            number = re.search(r"_f([0-9]+)$", stem)[1]
            for end in ("_left.png", "_right.png", ".json"): shutil.move(capture / (stem + end), stage.folder / f"{name}_f{number}{end}")
            (capture / (stem + "_sbs.png")).unlink(missing_ok=True)

    if not single_view(stage):
        if not walks: stage.unknown("this opening draws both eyes")
        if dll := os.environ.get("DS2VR_TRIAL_DLL"):
            other = Versus(stage)
            other.watch.stop(), other.load(dll), other.warm()
        stage.head(), stage.pause(8)
        before = status()
        for number, wait in enumerate((.8, 0, .4, 1.2), 1):  # a walk for each: he goes on for ten seconds while eight pictures are written
            stage.stick(0, 1), stage.pause(wait), burst(f"walk_off{number}"), stage.neutral(), stage.pause(1)
        now = status()
        stage.note(walks={key: now.get(key, 0) - before.get(key, 0) for key in COUNTS} | {key: now.get(key) for key in LAST})
        stage.expect(now.get("state") == "eyes", "the same walk without the option, to compare")
        return stage.expect(now.get("own_made", 0) > before.get("own_made", 0), "pictures were made between the drawn ones")
    original = starts(stage, {"own.single"})["own.single"]
    stage.head()
    for _ in range(30):  # its programs come first
        stage.pause(1)
        if status().get("one_eye_made", 0) > 30: break
    try:
        for kind in () if walks else ("still", "look", "hands", "turn"):
            for number, single in enumerate((0, 1, 1, 0)): way(single), part(f"{kind} {'one' if single else 'pair'} {number}", kind)
        for kind in ("still",) if walks else ("still", "hands", "turn"):
            for single in (0, 1):
                way(single), stage.stick(.5 * (kind == "turn"), 0, side="r")
                for i in range(60): stage.sim_sample(*move(kind, i * .02)), stage.pause(.01)
                burst(f"{kind}_{'one' if single else 'pair'}")
                stage.neutral(), stage.head()
        for single, name in ((0, "pair"), (1, "one"), (original, "his")) if walks else ((1, "one"),):
            way(single), part(f"walk {name}", "walk", 2 if walks else 3)
            if name == "his": stage.stick(0, 1), burst("walk_start"), stage.neutral(), stage.pause(1)  # the first refreshes of a walk
            before = status()
            stage.stick(0, 1), stage.pause(.8), burst(f"walk_{name}")
            rows[f"walk {name}"]["burst"] = {key: status()[key] - before[key] for key in ("one_eye_single", "one_eye_both")}
            stage.neutral(), stage.note(rows=rows)
        way(original), stage.look("last", full=True)
    finally:
        way(original), stage.neutral()
    stage.expect(all(row["state"] == "eyes" and not row["xr_failures"] for row in rows.values()), "the view stayed up")
    stage.expect(all(row["one_eye_made"] > .95 * row["pairs"] for name, row in rows.items() if "one" in name.split()), "every pair came whole to the headset")
    first = "walk one" if walks else "still one 1"
    stage.expect(rows[first]["one_eye_single"] > .9 * rows[first]["pairs"], "one eye is drawn")
