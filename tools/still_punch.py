"""Where the player's body stands and where the game's camera looks while he punches the air."""
import math

from human_ride import apart, heading
from quick_punch import row

PUNCHES, OWN, SPARE = 20, 4, 8  # with a lent blow, with the game's own, and more of either where the simulator loses some
STILL_CM, STILL_DEG = 3, 2  # of one who stands and breathes: a guess, no run has measured it yet
READ = 60  # frames of one answer, below which it was the last


def moved(stage, action):
    """What an action did to him: how far body and camera went at most from where they were, and how far they turned."""
    last, frames = stage.ask("path")["count"], []
    action()
    while new := stage.ask("path", str(last))["frames"]:
        frames, last = frames + [one for one in new if len(one) > 28], new[-1][0]
        if len(new) < READ:
            break
    if len(frames) < 10:
        stage.unknown(f"only {len(frames)} frames with the body in them")
    first = frames[0]
    far = lambda at: round(100 * max(math.dist(one[at:at + 2], first[at:at + 2]) for one in frames), 1)
    turned = lambda at: round(max(abs(apart(heading(*first[at:at + 2]), heading(*one[at:at + 2]))) for one in frames), 1)
    return dict(body_cm=far(20), camera_cm=far(2), body_deg=turned(23), camera_deg=turned(5))


def still(told):
    return max(told["body_cm"], told["camera_cm"]) <= STILL_CM and max(told["body_deg"], told["camera_deg"]) <= STILL_DEG


def punches(bout, rows, name, count):
    """Single punches from either hand in turn, until `count` of them were recognised. Those alone, each with what it moved."""
    kept = []
    for n in range(count + SPARE):
        shift = moved(bout.stage, lambda: row(bout, rows, name, (0,), "rl"[n % 2]))
        rows[-1].update(shift)
        if rows[-1]["thrown"]:
            kept.append(rows[-1])
        if len(kept) == count:
            return kept
    return bout.stage.unknown(f"the simulator gave {len(kept)} of {count} punches: {name}")
