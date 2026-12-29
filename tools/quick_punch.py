"""Quick series of punches, as a person throws them, and how many blows the game began for them."""
from human_melee import GUARD, REST, Bout
from human_motion import smooth

# With nobody near, the other hand counts from 0.5 s after the first (kAgainMs of core/punch_motion.cpp). His quickest were 0.26 s apart, before
# an enemy, where 0.18 s are enough. No scene has one.
SERIES = {"two": (0, .56), "three": (0, .56, 1.12), "his four": (0, .52, 1.12, 1.78)}
OUT, BACK, FAR, TRIES = .22, .20, -.59, 3
# As they went in S094, where twice of four times two fists had three blows.
ONE_MORE = (0, .26, .82, 1.51), .20, .22, -.64, 6
ENDS = 5  # seconds that the last blow of a row may take to end


def throw(bout, starts, first, out_s=OUT, back_s=BACK, far=FAR):
    """One hand after the other, each out at its own moment, while the one before may still be on its way home."""
    person, other = bout.person, {"r": "l", "l": "r"}

    def way(side):
        sign = 1 if side == "r" else -1
        goals = [(at, person.miss((.05 * sign, 1.44, far, *GUARD[side][3:]))) for n, at in enumerate(starts) if (first if n % 2 == 0 else other[first]) == side]

        def pose(t):
            at, goal = max(((at, goal) for at, goal in goals if t >= at), default=(0, GUARD[side]))
            out = smooth((t - at) / out_s) if t < at + out_s else 1 - smooth((t - at - out_s) / back_s)
            return (g + (e - g) * out for g, e in zip(GUARD[side], goal))
        return pose

    person.act(starts[-1] + out_s + back_s + .05, l=way("l"), r=way("r"))
    return person.step, person.gap


def counts(stage):
    now = stage.ask("fists", "status")
    return now["thrown"], stage.ask("fists")["blows"], now["all"].get("again", 0), now["all"].get("unasked", 0)


def row(bout, rows, name, starts, first, *how):
    """One series from the guard and back. True when each of its punches was recognised."""
    stage, person = bout.stage, bout.person
    person.act(.35, l=GUARD["l"], r=GUARD["r"], fist_l=(1, .9), fist_r=(1, .9))
    before = counts(stage)
    step, gap = throw(bout, starts, first, *how)
    person.act(.5, l=REST["l"], r=REST["r"], fist_l=(0, 0), fist_r=(0, 0))
    ended = stage.clock()
    stage.until("the row of blows over by itself", lambda: action(stage) == 1, ENDS)
    ended = stage.clock() - ended
    stage.pause(.3)
    thrown, blows, again, unasked = (b - a for a, b in zip(before, counts(stage)))
    rows.append(dict(what=name, first=first, punches=len(starts), thrown=thrown, blows=blows, again=again, unasked=unasked,
                     ended_s=round(ended, 1), step_cm=round(100 * step, 1), gap_ms=round(1000 * gap)))
    stage.note(quick=rows)
    return thrown == len(starts)


def action(stage):
    return (stage.ask("arms").get("held") or {}).get("action")


def series(bout):
    """His own series of 24 December, then each of the others from either hand until every punch of it was recognised."""
    rows = []
    starts, *how, times = ONE_MORE
    for _ in range(times):
        row(bout, rows, "as before", starts, "r", *how)
    for name, starts in SERIES.items():
        for first in "rl":
            for _ in range(TRIES):
                if row(bout, rows, name, starts, first):
                    break
    return rows


def missing(rows):
    """The series of which no try had every punch recognised."""
    whole = {(told["what"], told["first"]) for told in rows if told["thrown"] == told["punches"]}
    return [f"{name} from {first}" for name in SERIES for first in "rl" if (name, first) not in whole]
