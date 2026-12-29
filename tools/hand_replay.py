"""What lab/trials/handreplay.py does. A stretch of a motion log is played to the game over and over. The arms are asked for as often as they are told, and the
headset's pictures are taken at the seconds named. A step of the glove that the hand did not make is what it looks for."""
import json
import math
import os

import numpy as np
from numpy.fft import irfft2, rfft2
from PIL import Image

import hand_stop as still
from body_measure import minus
from one_eye_share import collect
from picture_forms import FIRST, LENS

TIMES = 6
PIXELS, FEW = 8, 12  # beside the glove's even way: half of what he saw, a pixel is 1.2 mm at the fist, and a hand that turns 5 degrees is read 5 off; and pictures at least
ALIKE = .6  # and so like the first one is the glove in all of them, or it was not read
GLOVE = {"left": (.528, .75, .588, .833), "right": (.528, .75, .277, .522)}  # his fist in the picture at both jumps of his-464: top, bottom, left, right
FIRST_WAY = .5  # seconds in which the hand comes from where it waits to the first pose of the file
STEP, SLOW = .008, .25  # metres that the glove goes between two answers while the hand goes slower than this, in metres a second


def find(picture, piece, near, reach=45):
    """The place of the piece in the picture, by its own pattern, near a place: (row, column, likeness of -1 to 1). Nothing where the piece is of one colour or too far out."""
    high, wide = piece.shape
    top, left = max(0, near[0] - reach), max(0, near[1] - reach)
    part, piece = picture[top:near[0] + high + reach, left:near[1] + wide + reach], piece - piece.mean()
    if part.shape[0] <= high or part.shape[1] <= wide or not piece.any(): return None
    seen = irfft2(rfft2(part) * np.conj(rfft2(piece, part.shape)), part.shape)[:part.shape[0] - high + 1, :part.shape[1] - wide + 1]
    one, two = (np.pad(np.cumsum(np.cumsum(part.astype(np.float64) ** power, 0), 1), ((1, 0), (1, 0))) for power in (1, 2))
    under = lambda sums: sums[high:, wide:] - sums[:-high, wide:] - sums[high:, :-wide] + sums[:-high, :-wide]
    like = seen / np.sqrt(np.maximum(under(two) - under(one) ** 2 / (high * wide), 1) * (piece ** 2).sum())
    row, column = np.unravel_index(like.argmax(), like.shape)
    return top + int(row), left + int(column), float(like[row, column])


def path(pictures, box):
    """Where the glove is in each picture, from the first, by the piece of the first that `box` names. Nothing unless every picture shows it: one that was not
    read is no proof of a glove that stood (R08)."""
    high, wide = pictures[0].shape
    top, bottom, left, right = (round(share * side) for share, side in zip(box, (high, high, wide, wide)))
    piece, at, places = pictures[0][top:bottom, left:right], (top, left), []
    for picture in pictures:
        found = find(picture, piece, at)
        if not found or found[2] < ALIKE: return None
        at = found[:2]
        places.append((at[1] - left, at[0] - top))
    return places


def beside(places, most=PIXELS):
    """How far the glove leaves its even way, and in which pictures. The way is a curve through the pictures, without those that lie beside it."""
    if not places or len(places) < FEW: return None
    at, places = np.arange(len(places)), np.asarray(places, float)
    kept = np.ones(len(places), bool)
    for _ in range(6):
        way = np.stack([np.polyval(np.polyfit(at[kept], axis[kept], 2), at) for axis in places.T], 1)
        off = np.hypot(*(places - way).T)
        kept = off <= max(most / 2, np.sort(off)[len(off) * 2 // 3])
    out = [int(i) for i in at if off[i] > most]
    return {"most": round(float(off.max()), 1), "at": out, "off": [[round(float(x), 1) for x in row] for row in places - way]}


def steps(track, hand):
    """[(seconds, metres)]: where the glove went further between two answers than the hand can have gone. hand: [(seconds, metres a second)] of the log."""
    found = []
    for (before, a), (now, b) in zip(track, track[1:]):
        quick = max((speed for at, speed in hand if before - .15 <= at <= now + .05), default=0)
        if before > FIRST_WAY and now - before < .12 and quick < SLOW and (gone := math.dist(a, b)) > STEP + quick * (now - before): found.append((round(now, 3), round(gone, 4)))
    return found


def read(path):
    """The batches of the file, and how fast the right hand went in them, a hand's breadth ahead of the grip too (`quick`, metres a second)."""
    with open(path, encoding="utf-8") as source: rows = [json.loads(line) for line in source]
    return [(row["t"], row["lines"]) for row in rows], [(row["t"], row["quick"]) for row in rows]


def run(stage):
    status = lambda: stage.ask("vr", "status")
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    batches, hand = read(os.environ["DS2VR_TRIAL_REPLAY"])
    moments = [float(x) for x in os.environ.get("DS2VR_TRIAL_AT", "").split(",") if x]
    rows = {}

    def play(name, wanted):
        """Its batches at their own pace; between two of them the arms are asked, and pictures at the moment wanted: the simulator writes one row at a time."""
        waiting, shots, track, i = {}, [], {"solved": [], "written": [], "base": []}, 0
        began = stage.clock()
        while i < len(batches):
            now = stage.clock() - began
            while i < len(batches) and batches[i][0] <= now:
                for line in batches[i][1]:
                    words = line.split()
                    waiting[tuple(words[:3 if words[0] == "hand" else 2])] = line
                i += 1
            lines, waiting = list(waiting.values()), {}
            if wanted and now >= wanted[0]:
                shot = f"{name}_{len(shots)}"
                shots.append((shot, (f"{stage.folder.name}-{shot}", stage.state()["captureFailures"])))
                lines += ["capture size {} {}".format(*still.SIZE), f"capture tag {shots[-1][1][0]}", f"capture next {still.FRAMES}"]
                wanted.pop(0)
            if lines: stage.sim_sample(*lines)
            one = stage.ask("arms")
            solved, back = (one.get("retarget") or {}).get("current") or {}, one.get("written") or {}
            wrist, eyes = (solved.get("right") or {}).get("wrist"), (solved.get("anchor") or {}).get("eyes")
            tip, stood = (((back.get("fingertips") or {}).get("right") or {}).get("middle") or {}).get("model"), (back.get("anchor") or {}).get("eyes")
            # What both of them hang on, which neither can tell: a point before the eyes, in the model. It rests while he stands.
            base = eyes and [at - .4 * way for at, way in zip(eyes, solved["anchor"].get("back") or (0, 0, 0))]
            for what, tick, place in (("base", solved.get("tick"), base), ("solved", solved.get("tick"), wrist and eyes and minus(wrist, eyes)), ("written", back.get("tick"), tip and stood and minus(tip, stood))):
                if place and (not track[what] or track[what][-1][0] != tick): track[what].append((tick, place, stage.clock() - began))
            stage.pause(.004)
        for shot in shots: collect(stage, *shot, still.FRAMES)
        track = {what: [((tick - seen[0][0]) / 1000 + seen[0][2], place) for tick, place, _ in seen] if (seen := found) else [] for what, found in track.items()}
        (stage.folder / f"{name}.json").write_text(json.dumps(track), encoding="utf-8")
        return {what: steps(found, [] if what == "base" else hand) for what, found in track.items()} | {"answers": len(track["solved"])}, [shot for shot, _ in shots]

    stage.sim(*LENS), stage.pause(1)
    try:
        if not stage.ask("set", "picture.form", "2").get("ok"): stage.unknown("this build has no forms of the picture")
        stage.pause(8), stage.sim("grip r 0", still.AWAY), stage.pause(1)
        for number in range(int(os.environ.get("DS2VR_TRIAL_STOPS", TIMES))):
            before = status()
            row, shots = play(f"play{number}", moments[number % len(moments):][:1] if moments else [])
            now = status()
            for shot in shots:
                for side in still.SIDES:
                    files = sorted(stage.folder.glob(f"{shot}_f*_{side}.png"))
                    grey = [np.asarray(Image.open(file).convert("L"), np.float32) for file in files]
                    row[f"{moments[number % len(moments)]}_{side}"] = beside(path(grey, GLOVE[side]))
            rows[f"play{number}"] = row | {key: now.get(key, 0) - before.get(key, 0) for key in ("pairs", "one_eye_single", "one_eye_both", "own_beyond", "own_stood", "xr_failures")}
            stage.note(plays=rows)
    finally:
        stage.ask("set", "picture.form", FIRST), stage.sim("fov profile"), stage.neutral()
    if min(row["answers"] for row in rows.values()) < 60: stage.unknown("the arms were told too seldom")
    unread = [f"{name} {key}" for name, row in rows.items() for key, one in row.items() if key[0].isdigit() and one is None]
    stage.expect(not any(row["solved"] or row["written"] or row["base"] for row in rows.values()), "the glove goes nowhere that the hand did not go: the arms")
    stage.expect(not any(one and one["at"] for row in rows.values() for key, one in row.items() if key[0].isdigit()), "nor in the pictures")
    if unread: stage.unknown(f"the glove was not read in every picture of {unread}")
