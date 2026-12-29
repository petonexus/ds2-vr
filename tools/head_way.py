"""How near the picture is to what the eyes should see while the head goes from side to side, without and with the way it has gone since a pair
was drawn (`own.place`). What is shown is held against what the game draws with the head at rest at that same place. And whether his sleeves tremble,
what a pair costs the card more, and rows of pictures of what has no such truth: a walk, a hand that moves, a turn of the head."""
import statistics

import numpy as np

import gpu_meter
import stage as stages
import versus
import versus_read
from card_time import CardTime, spent

# As far as his head goes in the 78 ms that a pair is old: 1.3 cm in one of ten refreshes at 15 cm a second, and three times that. And the look
# down at his own body, which goes along with the head while the ground stands. (metres to each side, degrees down)
WAYS, PLACES = {"slow": (.05, 0), "fast": (.15, 0), "down": (.05, 50)}, 6
HANDS = (-.2, 1.45, -.45, 0, 0, 0), (.2, 1.45, -.45, 0, 0, 0)  # in view: what is nearest is off the most, and hides the most
# The left cuff and both sleeves of these hands in the left eye, as shares of the picture: top, bottom, left, right.
SLEEVES = (.695, .765, .28, .37), (.82, .90, .18, .28), (.725, .81, .89, .975)
MORE = .3  # ms of the card that a pair may cost more, set before the first run


def side(reach, down):
    return versus.legs((0, (f"head pose {-reach} 1.7 0 0 {-down} 0",)), *((leg + .05, (f"head to {-reach if leg % 2 else reach} 1.7 0 0 {-down} 0 1000",)) for leg in range(5)))


def went(a, b, box, most=6):
    """How many pixels what is in this box of picture a has gone in picture b: down and to the right, to a part of a pixel."""
    top, bottom, left, right = (round(share * a.shape[side // 2]) for side, share in enumerate(box))
    patch, off = a[top:bottom, left:right], np.full((2 * most + 1,) * 2, np.inf)
    for y in range(-most, most + 1):
        for x in range(-most, most + 1):
            other = b[max(top + y, 0):bottom + y, max(left + x, 0):right + x]
            if other.shape == patch.shape: off[y + most, x + most] = ((other - other.mean() - patch + patch.mean()) ** 2).mean()
    at = np.unravel_index(off.argmin(), off.shape)

    def between(line, i):
        if not 0 < i < 2 * most or not np.isfinite(line[i - 1:i + 2]).all() or line[i - 1] + line[i + 1] <= 2 * line[i]: return i - most
        return i - most + (line[i - 1] - line[i + 1]) / (2 * (line[i - 1] - 2 * line[i] + line[i + 1]))
    return between(off[:, at[1]], at[0]), between(off[at[0]], at[1])


def trembles(pictures):
    """How unevenly his sleeves go from picture to picture, in pixels: by how much each step differs from the one before it, of the middle one of the boxes."""
    grey = [versus_read.grey(one).astype(np.float32) for one in pictures]
    each = []
    for box in SLEEVES:
        steps = np.array([went(a, b, box) for a, b in zip(grey, grey[1:])])
        each.append(float(np.sqrt((np.diff(steps, axis=0) ** 2).sum(-1).mean())))
    return round(statistics.median(each), 2)


def visit(run, name, reach, down):
    """One look at it, made again when the game took the camera meanwhile, as it does when he sits down to rest: then a flat screen is shown."""
    for again in ("", "b", "c"):
        if (row := look(run, name + again, reach, down))["eyes"]:
            return row
        run.stage.note(again=name)
    raise stages.Failed(f"{name}: the game keeps taking the camera")


def look(run, name, reach, down):
    """Percent of the pixels that are more than 30 off, at each of some places on the way, and at the same place twice. And what it takes of
    the card: how many pictures the mod makes for each pair of the game's, and how long each takes."""
    stage = run.stage
    stage.hands(*HANDS)
    stage.pause(.5)
    before = stage.ask("vr", "status")
    run.burst(name, 3 * PLACES, versus.SMALL, side(reach, down), at=2.4)
    after = stage.ask("vr", "status")
    made, pairs = (after.get(key, 0) - before.get(key, 0) for key in ("own_made", "pairs"))
    row = versus_read.frames(stage.folder, f"{run.label}{name}")
    shown = row[::3]
    rest, eyes = [], [record for record, _ in shown]
    for number, (record, _) in enumerate([*shown, shown[0]]):
        head = record["head"]
        stage.sim(f"head pose {' '.join(f'{value:.6f}' for value in (*head['pos'], *head['ypr']))}")
        stage.pause(.7)
        run.take(f"{name}-rest{number}", 1, versus.SMALL)
        rest += versus_read.frames(stage.folder, f"{run.label}{name}-rest{number}")
        eyes.append(rest[-1][0])
    off = lambda a, b: statistics.fmean(versus_read.wrong(versus_read.picture(a, eye), versus_read.picture(b, eye), rim=24)["all"] for eye in ("left", "right"))
    return {"off": [round(off(stem, true), 2) for (_, stem), (_, true) in zip(shown, rest)], "noise": round(off(rest[-1][1], rest[0][1]), 2),
            "trembles": trembles([versus_read.picture(stem, "left") for _, stem in row]),
            "made_a_pair": round(made / max(pairs, 1), 2), "card_us": after.get("own_card_us"),
            "eyes": all(any(layer.get("type") == "projection" for layer in record.get("layers", [])) for record in eyes)}


def compare(stage):
    """Percent off and how much the sleeves tremble for each way, without and with: {"slow without": ...}. The setting is left off, as every opening starts."""
    run, rows = versus.Versus(stage), {}
    run.watch.stop()  # it reads the simulator's state file all the time
    try:
        run.warm()
        for number, on in enumerate((0, 1, 1, 0)):
            stage.ask("set", "own.place", str(on))
            run.label = f"{number}-"
            for name, (reach, down) in WAYS.items():
                rows.setdefault(f"{name} {'with' if on else 'without'}", []).append(visit(run, name, reach, down))
                stage.note(rows=rows)
    finally:
        stage.ask("set", "own.place", "0")
        run.close()
    return ({name: round(statistics.fmean(value for row in found for value in row["off"]), 2) for name, found in rows.items()},
            {name: round(statistics.fmean(row["trembles"] for row in found), 2) for name, found in rows.items()})


def price(stage, seconds=3.6, reach=.1):
    """What a pair costs the card while the head goes from side to side, in ms, without and with the way of the head: ten visits, whichever is first in a
    pair of them last in the next. Each pair of visits gives one difference, so their spread is the error."""
    run, meter, game, rows = versus.Versus(stage), CardTime(), stage.state().get("pid"), []
    run.watch.stop()

    def one(on):
        stage.ask("set", "own.place", str(on))
        run.send(f"head pose {-reach} 1.7 0 0 -25 0"), stage.pause(.6)
        held = gpu_meter.held(stage)
        a, first = meter.read(), stage.ask("vr", "status")
        for leg in range(round(seconds / .9)):
            run.send(f"head to {-reach if leg % 2 else reach} 1.7 0 0 -25 0 900"), stage.pause(.9)
        b, last = meter.read(), stage.ask("vr", "status")
        pairs = max(last["pairs"] - first["pairs"], 1)
        ms = sum(value for (pid, _, engine), value in spent(a, b).items() if pid == game and engine in ("3D", "Compute"))
        rows.append({"on": on, "card_ms": round(ms / pairs, 2), "pairs": pairs, "made": round((last.get("own_made", 0) - first.get("own_made", 0)) / pairs, 2),
                     "own_us": last.get("own_card_us"), "card_mb": held})
        stage.note(rows=rows)

    try:
        run.warm()
        stage.hands(*HANDS), stage.pause(1)
        for on in (0, 1, 1, 0, 0, 1, 1, 0, 0, 1): one(on)
    finally:
        stage.ask("set", "own.place", "0")
        run.close()
    each = [(b["card_ms"] - a["card_ms"]) * (1 if b["on"] else -1) for a, b in zip(rows[::2], rows[1::2])]
    return {"ms": round(statistics.fmean(each), 2), "error": round(statistics.stdev(each) / len(each) ** .5, 2), "each": [round(value, 2) for value in each],
            "pairs": min(row["pairs"] for row in rows), "timed": all(row["card_ms"] for row in rows)}


def moves(stage):
    """32 pictures in a row, without and with: the head goes to the side, a hand goes across the view, he walks, he walks along what is beside him, the head turns."""
    at_rest, looks_down = "hand r to grip 0.2 1.45 -0.45 0 0 0 200", "1.7 0 0 -25 0"
    ways = {"sway": ((f"head pose -.2 {looks_down}", at_rest), (f"head to .2 {looks_down} 1600",), 0, 0),
            "hand": ((f"head pose 0 {looks_down}", "hand r to grip -0.25 1.5 -0.45 0 0 0 200"), ("hand r to grip 0.35 1.5 -0.45 0 0 0 1600",), 0, 0),
            "walk": ((f"head pose -.1 {looks_down}", at_rest), (f"head to .1 {looks_down} 1600",), 0, 1),
            "aside": ((f"head pose -.1 {looks_down}", at_rest), (f"head to .1 {looks_down} 1600",), 1, 0),
            "turn": (("head pose 0 1.7 0 -25 -25 0", at_rest), ("head to 0 1.7 0 25 -25 0 1600",), 0, 0)}
    run = versus.Versus(stage)
    run.watch.stop()
    try:
        run.warm()
        stage.hands(*HANDS)
        for on in (0, 1):
            stage.ask("set", "own.place", str(on))
            run.label = f"{'with' if on else 'without'}-"
            for name, (first, then, x, y) in ways.items():
                back = -1 if on else 1  # there and back again, so that both see the same ground
                stage.stick(x * back, y * back)
                run.burst(name, 32, versus.SMALL, versus.legs((0, first), (.9, then)), at=1.2)
                stage.stick(0, 0)
    finally:
        stage.ask("set", "own.place", "0")
        run.close()
    return run.shots
