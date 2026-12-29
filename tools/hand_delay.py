"""How soon the hand in the picture follows the real one: what the trials `handjump` and `handreach` share."""
import math
import os
import statistics

import versus
import versus_read

# A visit's moves, out and back by turns, one in each burst, spread over a pair's time. `mean_ms` is the area over the curve, which does
# not come in whole refreshes as `half_ms` does.
MOVES, CYCLE = 10, 1 / 30


def told(moves):
    means = [one["mean_ms"] for one in moves]
    return {"moves": len(moves), "mean_ms": round(statistics.fmean(means), 1), "error_ms": round(statistics.stdev(means) / math.sqrt(len(means)), 1), "all": moves}


def compare(stage, rest, move, read, at=.5, switch=None, moves=MOVES):
    """`moves` in each of a build's two visits, from `rest`: `move(number, seconds)` is one of them, which sets out then. With two builds in DS2VR_VERSUS, or with
    `switch(on)`, which turns something of this build off and on: how much later the hand is with the second, and the standard error, in ms."""
    run, found = versus.Versus(stage), {}
    run.watch.stop()  # it reads the simulator's state file all the time
    builds = [(name, dll) for name, dll, *_ in versus.visits(os.environ.get("DS2VR_VERSUS"))]
    try:
        for number, (name, dll) in enumerate([("off", None), ("on", None), ("on", None), ("off", None)] if switch else builds, 1):
            run.label = run.load(dll) or f"{name}{number}-" if dll else f"{name}{number}-" if switch else ""
            if switch:
                switch(name == "on")
            if dll or number == 1:
                run.quiet(), run.warm()
            stage.neutral(), run.send(*rest), stage.pause(.5)
            for one in range(moves if dll or switch else 2 * moves):
                run.burst(f"hand{one}", versus.BURST, versus.SMALL, move(one, .56 + CYCLE * (one % moves) / moves), at=at)
                found.setdefault(name or "this", []).extend(read(versus_read.frames(stage.folder, f"{run.label}hand{one}")))
    finally:
        run.close()
    stage.note(hand=(rows := {name: told(one) for name, one in found.items() if len(one) > 1}))
    stage.expect(found and all(len(one) >= 1.6 * moves for one in found.values()), "nearly every move was seen")
    if len(rows) != 2:
        return None
    old, new = rows.values()
    stage.note(later_ms=(later := round(new["mean_ms"] - old["mean_ms"], 1)), error_ms=(error := round(math.hypot(old["error_ms"], new["error_ms"]), 1)))
    return later, error, old, new
