"""How many dots the mod's own pictures have at a hand that turns over fast, without and with the hand's own way (`own.hands`). A dot is a spot
of the ground in the glove, or of the glove on the ground, with the other thing on all sides. What the same place shows at rest counts for nothing."""
import os
import statistics

import numpy as np

import motion_log
import versus
import versus_read

# The right hand before the eyes with its fingers up, first its back and then its palm: 160 degrees in 110 ms, which is 48 from one pair to the next,
# as his own hand turned on 25 December. HALF: of the headset's picture, so that a dot is still seen and the game does not stand for it.
HALF, SHOWN, MS = (1032, 1104), 24, 110
AT, BACK, PALM = "hand r to grip 0.05 1.58 -0.42", "0 70 -80", "0 70 80"
HIS = 40  # pictures of his own turn: 0.44 s
AROUND = .15, .75, .3, .8  # of the picture, where that hand is: top, bottom, left, right
RING = [(y, x) for y in range(-3, 4) for x in range(-3, 4) if max(abs(y), abs(x)) == 3]


def dots(a, step=30):
    """The pixels that are `step` lighter than all of the ring three pixels around them, but for two of it, or as much darker."""
    top, bottom, left, right = (round(share * a.shape[side // 2]) for side, share in enumerate(AROUND))
    grey = versus_read.grey(a).astype(np.float32)
    ring = np.sort(np.stack([np.roll(grey, at, (0, 1)) for at in RING]), 0)
    return int(((grey > ring[-3] + step) | (grey < ring[2] - step))[top:bottom, left:right].sum())


def turned(run, name):
    """Of one turn: the most dots of a picture, the mean over the turn, and the mean where the hand rests again."""
    run.burst(name, SHOWN, HALF, versus.legs((0, ("head pose 0 1.7 0 0 -10 0", f"{AT} {BACK} 200")), (.9, (f"{AT} {PALM} {MS}",))), at=.88)
    each = [dots(versus_read.picture(stem, "left")) for _, stem in versus_read.frames(run.stage.folder, f"{run.label}{name}")]
    moving, rest = each[:-8], statistics.fmean(each[-4:])
    return {"most": max(moving) - rest, "mean": round(statistics.fmean(moving) - rest, 1), "rest": rest, "each": each}


def due(steps):
    """What a player did (motion_log.exported), as commands by their time: all that is due at once, each hand and button as it is by then."""
    steps = list(steps)

    def pose(t):
        now = {}
        while steps and steps[0][0] <= t:
            for line in steps.pop(0)[1]:
                now[tuple(line.split()[:3 if line.startswith("hand") else 2])] = line
        return tuple(now.values())
    return pose


def his(run, name):
    """The pictures of his own turn: DS2VR_TRIAL_REPLAY is the file of tools/motion_log.py --export, DS2VR_TRIAL_AT the second of the first picture."""
    run.burst(name, HIS, HALF, due(motion_log.exported(os.environ["DS2VR_TRIAL_REPLAY"])), at=float(os.environ["DS2VR_TRIAL_AT"]))
    return {"shown": len(versus_read.frames(run.stage.folder, f"{run.label}{name}"))}


def compare(stage, turns=8, turned=turned):
    """The dots of the turns without and with: {"without": [...], "with": [...]}. The setting is left off, as every opening starts."""
    run, rows = versus.Versus(stage), {"without": [], "with": []}
    run.watch.stop()
    try:
        run.warm()
        for number in range(2 * turns):
            on = number % 4 in (1, 2)
            stage.ask("set", "own.hands", str(int(on)))
            run.label = f"{number}-"
            rows["with" if on else "without"].append(turned(run, "with" if on else "without"))
            stage.note(rows=rows)
    finally:
        stage.ask("set", "own.hands", "0")
        run.close()
    return rows
