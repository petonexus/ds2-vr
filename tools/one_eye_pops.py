"""What lab/trials/oneeyepops.py does: every refresh around the change between one drawn eye and both, and what stood in one pair alone there."""
import math
import os

import numpy as np
from PIL import Image

import picture_forms
from one_eye_share import collect, order, starts
from picture_forms import FIRST, LENS

WAYS = "step=0;step=1;step=2;step=1,field=1"  # of own.step and own.field (src/ds2/one_eye.h), DS2VR_TRIAL_WAYS names others
YAWS = "0,120,240"          # where he looks, DS2VR_TRIAL_YAWS names others
FRAMES, PART = 32, 4        # refreshes in a row, at a fourth of the size: a third of a second. The simulator refuses more
CELL, LEAP, SHARE = 12, 14, .4  # pixels of a block, grey levels that it leaves both its neighbours by, and how much of that these may differ
FEW = 4                     # blocks at once that count as nothing: a bird, a blade of grass
HAND = (.12, 1.25, -.42)    # low in the picture, and only what lies above two thirds of it is read


def blinks(pictures):
    """For each picture, how many blocks leave the pictures before and after it to the same side, while those two agree. A thing of one pair stands
    for up to four refreshes, so the neighbours are taken one to four away. [(blocks, the strongest in grey levels, the widest row, the highest column)]"""
    shapes = [np.asarray(one, dtype=np.float32) for one in pictures]
    cell = max(1, min(CELL, *shapes[0].shape))
    high, wide = (size // cell for size in shapes[0].shape)
    cells = [one[:high * cell, :wide * cell].reshape(high, cell, wide, cell).mean((1, 3)) for one in shapes]
    found = []
    for i, now in enumerate(cells):
        best = np.zeros_like(now)
        for before in range(1, 5):
            for after in range(1, 5):
                if i < before or i + after >= len(cells) or before + after > 5: continue
                a, b = now - cells[i - before], now - cells[i + after]
                leap = np.where(np.sign(a) == np.sign(b), np.minimum(abs(a), abs(b)), 0)
                best = np.maximum(best, np.where(abs(a - b) < SHARE * leap, leap, 0))
        bad = best > LEAP
        found.append((int(bad.sum()), round(float(best.max()), 1), int(bad.sum(1).max()), int(bad.sum(0).max())))
    return found


def ways(text):
    return [(one.replace("=", "").replace(",", "-"), {f"own.{key}": value for key, value in (part.split("=") for part in one.split(","))}) for one in text.split(";")]


def run(stage):
    rows, status = {}, lambda: stage.ask("vr", "status")
    view = stage.state()["recommendedViews"][0]
    size = view["width"] // PART, view["height"] // PART

    def hand(t):
        x, y, z = HAND
        stage.sim_sample(f"hand r grip pose {x + .08 * math.sin(14 * t):.4f} {y} {z} 0 0 0")

    def change(name, first, then):
        """`first` and `then`: whether the hand is quick before and after one second. Both eyes come at once, one eye 330 ms after the hand rests."""
        before, began, tag = status(), stage.clock(), None
        while (t := stage.clock() - began) < 1.9:
            if first if t < 1 else then: hand(t)
            if tag is None and t >= (.85 if then or not first else 1.2): tag = order(stage, name, FRAMES, size)
            stage.pause(.01)
        collect(stage, name, tag, FRAMES)
        after, seen = status(), {}
        for side in ("left", "right"):
            files = sorted(stage.folder.glob(f"{name}_f*_{side}.png"))
            gray = [(one := np.asarray(Image.open(path).convert("L")))[:len(one) * 2 // 3] for path in files]
            found = blinks(gray)
            worst = max(range(len(found)), key=lambda i: found[i])
            seen[side] = {"worst": found[worst], "at": files[worst].name, "refreshes": sum(one[0] > FEW for one in found)}
            for i, path in enumerate(files):  # the four around the worst one stay for the eye
                if abs(i - worst) > 4: path.unlink(), path.with_name(path.name.replace(f"_{side}.png", ".json")).unlink(missing_ok=True)
        rows[name] = seen | {key: after.get(key, 0) - before.get(key, 0) for key in ("one_eye_single", "one_eye_both", "pairs")} | {"percent": after.get("eye_percent"), "made_us": after.get("one_eye_card_us")}
        stage.note(changes=rows)

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    asked = ways(os.environ.get("DS2VR_TRIAL_WAYS", WAYS))
    usual = starts(stage, {key for _, settings in asked for key in settings} | {"own.step", "own.field", "own.single"})
    stage.sim(*LENS), stage.head(), stage.pause(1)
    try:
        if not stage.ask("set", "picture.form", "2").get("ok"): stage.unknown("this build has no forms of the picture")
        stage.pause(8)
        for yaw in map(int, os.environ.get("DS2VR_TRIAL_YAWS", YAWS).split(",")):
            stage.sim(f"head pose 0 1.7 0 {yaw} 4 0"), stage.pause(2)
            for name, settings in asked:
                for key, value in (usual | {"own.single": "1"} | settings).items():
                    if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
                stage.pause(2.5)
                change(f"{name}_y{yaw}_both", False, True), change(f"{name}_y{yaw}_one", True, False)
                change(f"{name}_y{yaw}_rest", False, False)
    finally:
        for key, value in usual.items(): stage.ask("set", key, value)
        stage.ask("set", "picture.form", FIRST), stage.sim("fov profile"), stage.neutral()
    count = lambda name: sum(rows[one][side]["refreshes"] for one in rows if one.startswith(f"{name}_y") for side in ("left", "right"))
    total = {name: count(name) for name, _ in asked}
    stage.note(blinks=total)
    stage.expect(any(row["one_eye_both"] and row["one_eye_single"] for row in rows.values()), "the kinds did change")
    stage.expect(total.get("step1", 0) == 0, f"nothing stands in one pair alone with the way of now: {total}")
