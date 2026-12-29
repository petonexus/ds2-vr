"""The way to the figures near the ground, on a copy of the scene `vehicle`: with the truck over the water and up the other bank, then on
foot to a place that one of them stands beside (issue 58). The places are on the map, so it does not matter which way the truck faces."""
import math

from human_ride import apart, heading

BANK, THERE = (2333.0, 783.0), (2365.5, 669.0)  # S114/002, metres
RIDE, WALK, NEAR = 60, 90, 2.5                  # seconds at most with the gas held and on foot, and metres from the place
WATER, CLIMBS, ROLLS = 107, 1.2, 2              # metres of height that only the water is below, metres over it on the bank, and seconds on from there
STUCK, ROUND = 2, 70                            # metres in as many seconds that a walk makes at least, and degrees that lead round what stands there


def row(stage):
    """The newest frame of `path` with the body of the player in it."""
    for _ in range(20):
        rows = [r for r in stage.ask("path", str(max(0, stage.ask("path")["count"] - 4))).get("frames", []) if len(r) > 28]
        if rows: return rows[-1]
        stage.pause(.1)
    return stage.unknown("no frame with the player's body in it")


def toward(now, place): return heading(*(there - here for there, here in zip(place, now[20:22])))


def ride(stage):
    began, lowest, dry = stage.clock(), math.inf, None
    stage.sim("trigger r 1")
    while (t := stage.clock() - began) < RIDE:
        now = row(stage)
        off = apart(heading(*now[23:25]), toward(now, BANK)) if dry is None else 0
        stage.stick(max(-1, min(1, -off / 12)) if abs(off) > 2 else 0, 0)
        lowest = min(lowest, now[22])
        if dry is None and lowest < WATER and now[22] > lowest + CLIMBS: dry = t
        if dry is not None and t > dry + ROLLS: break
        stage.pause(.1)
    stage.neutral()
    if dry is None: stage.unknown(f"the truck did not come up the other bank: {now[20:23]}")
    stage.pause(.5)
    stage.press("x", 180)
    stage.until("on foot", lambda: (stage.ask("arms").get("held") or {}).get("action") == 1 and stage.ask("vr", "status").get("state") == stage.ready, 15)


def find(stage):
    """The degrees that the head is turned by once he stands there, looking along his way."""
    stage.ask("path", "start")
    stage.pause(.5)
    ride(stage)
    began, yaw, side, since, last = stage.clock(), 0, 0, 0, row(stage)
    while (gap := math.dist((now := row(stage))[20:22], THERE)) > NEAR:
        if (t := stage.clock() - began) > WALK: stage.unknown(f"the walk ended {gap:.0f} m from the figures")
        yaw = max(-170, min(170, apart(heading(*now[14:16]), toward(now, THERE))))
        stage.head(yaw + side)
        stage.stick(0, 1)
        if t - since > STUCK:
            side = 0 if math.dist(now[20:22], last[20:22]) > STUCK else -ROUND if side > 0 else ROUND
            last, since = now, t
        stage.pause(.25)
    stage.stick(0, 0)
    stage.head(yaw)
    return yaw
