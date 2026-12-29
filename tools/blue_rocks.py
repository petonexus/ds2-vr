"""Blue patches on the rocks at the right of slope-2, first asked about in S105: whether they come with the change to the larger eyes or
without any change too, and whether a scan of the game's sensor looks the same. lab/trials/besidecost.py runs this with DS2VR_TRIAL_PICTURES=blue.
Pictures of 25 December 2026 (S106, trial 002) already have them on the same rocks, with one eye and with both."""
import numpy as np
from PIL import Image

from one_eye_share import burst
from picture_forms import FIRST, as_he_sees
from sensor_measure import scan
from stage import Unknown

WHOLE = "3"
AT = (.3, 1, 2, 5)          # seconds after the change, or after as long a wait without one
SIZE, ROW = (672, 720), 8   # a quarter of what he sees, and so many refreshes in a row: from one to the next the patches are elsewhere
BELOW = .57                 # of the height: the rocks begin there, the sky is above
MUCH = 100                  # pixels: 21208 of 2688 x 2880 were blue in the picture that was asked about, 1300 at this size. The lights of the gloves make 10 to 20
SEEN_BY_CHANCE = 2          # of three changes. With fewer, and none without a change, it may be chance


def blue(path):
    """Pixels of that blue below the sky."""
    rgb = np.asarray(Image.open(path).convert("RGB"))
    rgb = rgb[int(BELOW * len(rgb)):]
    return int(((rgb[..., 2] > 200) & (rgb[..., 1] > 130) & (rgb[..., 0] < 70)).sum())


@as_he_sees
def run(stage):
    rows = {}

    def look(name, began, at):
        stage.pause(max(0, began + at - stage.clock()))
        after, sensor = round(stage.clock() - began, 2), stage.ask("scanner")
        burst(stage, name, ROW, size=SIZE)
        found = {eye: [blue(path) for path in sorted(stage.folder.glob(f"{name}_f*_{eye}.png"))] for eye in ("left", "right")}
        rows[name] = {"after": after, "scans": sensor.get("scans"), "running": sensor.get("running"), "most": max(map(max, found.values())), **found}
        stage.note(rows=rows)

    if not stage.ask("vr", "status").get("own_frames"): stage.unknown("this opening does not make its own frames")
    try:
        for turn in range(3):
            for kind in ("stays", "changes"):
                stage.ask("set", "picture.form", FIRST), stage.head(), stage.pause(3)
                if kind == "changes": stage.ask("set", "picture.form", WHOLE)
                began = stage.clock()
                for at in AT: look(f"{kind}{turn}-{at}", began, at)
        stage.ask("set", "picture.form", FIRST), stage.pause(1)
        try: scan(stage, 1.7, False)
        except Unknown as why: stage.note(scan=str(why))  # it is there to compare with, and the answer does not hang on it
        began = stage.clock()
        for at in (.1, .8, 1.5): look(f"scan-{at}", began, at)
    finally:
        stage.ask("set", "picture.form", FIRST), stage.neutral()
    seen = {kind: {name: row["after"] for name, row in rows.items() if name.startswith(kind) and row["most"] > MUCH} for kind in ("stays", "changes", "scan")}
    stage.note(seen=seen)
    if not seen["stays"]:
        turns = {name.split("-")[0] for name in seen["changes"]}
        if len(turns) < SEEN_BY_CHANCE: stage.unknown(f"blue came after {len(turns)} of 3 changes and never without one: that may be chance")
    stage.expect(seen["stays"], f"the blue comes without a change of the form too, and not only after one: {seen}")
