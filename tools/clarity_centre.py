"""How sharp the middle and the sides of each eye are, apart, at rest and in a turn, with what the pair costs beside it.

    python tools/clarity_centre.py BEFORE AFTER     two folders of lab/trials/claritycentre.py from the same scene
"""
import json
import math
import sys
from pathlib import Path

MIDDLE, SIDES = 20, 35  # degrees from the axis of the eye: inside the first, outside the second
STILLS, TURNING = 3, 3
WINDOW_SECONDS = 8


def window(stage, name):
    """Pairs that the game drew and the headset took, and the whole card, over some seconds."""
    from gpu_meter import meter
    keys = ("pairs", "stereo_unique", "frames")
    first, began, cards = stage.ask("vr", "status"), stage.clock(), []
    while stage.clock() - began < WINDOW_SECONDS:
        stage.pause(.5)
        cards.append(meter.read())
    last, seconds = stage.ask("vr", "status"), stage.clock() - began
    cards = [card for card in cards if card]
    result = {f"{key}_per_second": round((last.get(key, 0) - first.get(key, 0)) / seconds, 1) for key in keys}
    if cards:
        middle = sorted(cards, key=lambda card: card["busy_percent"])[len(cards) // 2]
        result |= dict(busy_percent=middle["busy_percent"], used_mb=max(card["used_mb"] for card in cards))
    stage.note(**{f"cost_{name}": result})


def run(stage):
    stage.head()
    now = stage.ask("vr", "status")
    stage.note(eye=[now.get("eye_width"), now.get("eye_height")], frame_generation=now.get("frame_generation"),
               render_scale=now.get("render_scale_percent"), sharpness=now.get("sharpness_percent"))
    stage.pause(2)  # DLSS builds its picture over frames
    for i in range(STILLS):
        stage.look(f"still{i}", full=True)
    window(stage, "still")
    try:
        stage.stick(1, 0, side="r")
        stage.pause(1)
        for i in range(TURNING):
            stage.picture(f"turning{i}", 1, True)
        window(stage, "turning")
    finally:
        stage.stick(0, 0, side="r")


def regions(width, height, fov):
    """The masks of the middle and of the sides, from the tangents of the eye's own field."""
    import numpy as np
    left, right, up, down = (math.tan(angle) for angle in fov)
    x = left + (np.arange(width) + .5) / width * (right - left)
    y = up + (np.arange(height) + .5) / height * (down - up)
    away = np.degrees(np.arctan(np.hypot(*np.meshgrid(x, y))))
    return dict(middle=away <= MIDDLE, sides=away >= SIDES)


def sharpness(light, mask):
    """Slope of the outlines (the steepest twentieth), of the textures (the rest above the middle) and what a 3x3 blur loses."""
    import numpy as np
    at = light.astype(np.float32)
    slope = np.hypot(at[1:-1, 2:] - at[1:-1, :-2], at[2:, 1:-1] - at[:-2, 1:-1]) / 2
    wide = (at[:, :-2] + 2 * at[:, 1:-1] + at[:, 2:]) / 4
    fine = at[1:-1, 1:-1] - (wide[:-2] + 2 * wide[1:-1] + wide[2:]) / 4
    inside = mask[1:-1, 1:-1]
    values, lost = np.sort(slope[inside]), fine[inside]
    half, steep = len(values) // 2, len(values) * 19 // 20
    return dict(outline=float(values[steep:].mean()), texture=float(values[half:steep].mean()), fine=float(np.sqrt((lost ** 2).mean())))


def measure(folder, name):
    import numpy as np
    from PIL import Image
    record = json.loads((folder / f"{name}.json").read_text(encoding="utf-8"))
    out = {}
    for eye, view in zip(("left", "right"), record["views"]):
        picture = np.asarray(Image.open(folder / f"{name}_{eye}.png").convert("RGB"), np.float32)
        light = picture @ np.array([.25, .625, .125], np.float32)
        field = [math.radians(view["fovDeg"][edge]) for edge in "lrud"]  # the headset's, not the one that the mod drew
        for region, mask in regions(light.shape[1], light.shape[0], field).items():
            out[f"{region} {eye}"] = sharpness(light, mask)
    return out


def table(folder):
    """The mean over the pictures of each kind."""
    out = {}
    for kind, count in (("still", STILLS), ("turning", TURNING)):
        shots = [measure(folder, f"{kind}{i}") for i in range(count) if (folder / f"{kind}{i}.json").exists()]
        for place in shots[0] if shots else ():
            out[f"{kind} {place}"] = {key: sum(shot[place][key] for shot in shots) / len(shots) for key in shots[0][place]}
    return out


def main(folders):
    if len(folders) != 2:
        print(__doc__)
        return 1
    before, after = (table(Path(folder)) for folder in folders)
    for place, first in before.items():
        print(f"{place:20}" + "  ".join(f"{key} {value:6.2f} to {after[place][key]:6.2f} ({100 * (after[place][key] / value - 1):+5.1f}%)"
                                        for key, value in first.items()))
    for folder in folders:
        numbers = json.loads((Path(folder) / "result.json").read_text(encoding="utf-8")).get("numbers", {})
        print(Path(folder).name, {key: numbers.get(key) for key in ("eye", "render_scale", "cost_still", "cost_turning")})
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
