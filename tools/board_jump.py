"""The board by his whole body: the jump (core/board_jump.h), what the pad had and how high it went, and the turbo (core/board_boost.h)."""
import math

from body_measure import BoardRun, camera
from human_ride import apart, heading

A = 0x1000
EYES, KNEES = 1.7, .12           # metres: his head came up by 12 and by 15 cm (S009, 4:01 and 4:07)
LOW, FACE = -.74, 0.             # his hands from his eyes, before and after
# Degrees to the left. Straight ahead of where he is parked on open-ground a tree stops the board after 19 m and 2.7 s at half throttle.
# The road goes by it on the right (S107/015-boardrun, both pictures).
ROAD, THROTTLE = -20, .6


def pose(head, hands):
    return [f"head pose 0 {head:.3f} 0 0 0 0", *(f"hand {side} grip pose {x} {head + hands:.3f} -.3 0 0 0" for side, x in (("l", -.25), ("r", .25)))]


def rises(stage, knees):
    """He bends and comes up with both arms in half a second, and stands. The presses of A, how long they were, and the way of the board up."""
    stage.sim(*pose(EYES, LOW))
    stage.pause(1)
    ground = stage.ask("path", "marks", "latest")["frames"][-1]
    for i in range(1, 9):
        stage.sim_sample(*pose(EYES - knees * i / 8, LOW))
        stage.pause(.04)
    presses, was, high, began = 0, 0, ground[22], stage.clock()
    for i in range(1, 91):
        part = min(1, i / 12)
        lines = pose(EYES - knees * (1 - part), LOW + (FACE - LOW) * part)
        if i <= 12:
            stage.sim_sample(*lines)
        stage.pause(.03)
        now = stage.ask("pad", "status").get("buttons", 0) & A
        presses, was = presses + bool(now and not was), now
        high = max(high, stage.ask("path", "marks", "latest")["frames"][-1][22])
        if stage.clock() - began > 2.5:
            break
    stage.sim(*pose(EYES, LOW))
    return {"presses": presses, "up_m": round(high - ground[22], 2)}


def run_board_jump(stage):
    ride, seen = BoardRun(stage), {}
    stage.note(board_jump=seen)
    stage.ask("path", "start")
    try:
        stage.pause(.35)
        ride.sample(0)  # says so if he does not ride it
        seen["arms"] = rises(stage, 0)
        seen["jump"] = rises(stage, KNEES)
        stage.look("after-the-jump")
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.head()
        stage.hands()
    stage.expect(seen["arms"]["presses"] == 0, f"arms alone press nothing: {seen}")
    stage.expect(seen["jump"]["presses"] == 1, f"knees and arms are one press: {seen}")
    # A slope lifts the board as well, but he stands still here: his own click made it jump at 4:01.
    stage.expect(seen["jump"]["up_m"] > .15 > seen["arms"]["up_m"], f"the board jumps: {seen}")


def rides(stage, seconds, bend, pressure, way):
    """He rides for that long with his knees bent that far, and steers to go that way. Whether the turbo is on, how often it went on by
    then, and the speed over the last half second."""
    stage.sim(*pose(EYES - bend, LOW), f"trigger r {pressure}")
    end, rows = stage.clock() + seconds, []
    while not rows or rows[-1][0] < end:
        frame = camera(stage)["frame"]
        rows.append((stage.clock(), *frame[20:22]))
        off = apart(heading(*frame[23:25]), way)
        stage.stick(max(-1, min(1, -off / 12)) if pressure and abs(off) > 2 else 0, 0)
        stage.pause(.05)
    status, last = stage.ask("vr", "status"), rows[-1]
    first = next(row for row in rows if row[0] >= last[0] - .5)
    return {"on": status.get("board_turbo"), "times": status.get("board_turbos"), "off_deg": round(off),
            "speed": round(math.dist(first[1:], last[1:]) / max(.01, last[0] - first[0]), 1)}


def run_board_turbo(stage):
    ride, seen = BoardRun(stage), {}
    stage.note(board_turbo=seen)
    stage.ask("set", "board.turbo", "1")
    stage.ask("path", "start")
    try:
        stage.sim(*pose(EYES, LOW))
        stage.pause(1)
        ride.sample(0)  # says so if he does not ride it
        way = heading(*camera(stage)["frame"][23:25]) + ROAD
        seen["parked"] = rides(stage, 1, .35, 0, way)
        seen["stands"] = rides(stage, 1.5, 0, THROTTLE, way)
        seen["crouches"] = rides(stage, 1.5, .35, THROTTLE, way)
        seen["stands again"] = rides(stage, 1, 0, THROTTLE, way)
        stage.sim("trigger r 0")
        stage.look("after-the-turbo")
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.stick(0, 0)
        stage.head()
        stage.hands()
    began = seen["parked"]["times"]
    if began is None:
        stage.unknown("the mod does not say anything of the turbo")
    if min(seen["stands"]["speed"], seen["crouches"]["speed"]) < 1:
        stage.unknown(f"something stands in his way, or the board does not go: {seen}")
    stage.expect(not seen["parked"]["on"], f"knees that bend without the trigger ask for nothing: {seen}")
    stage.expect(not seen["stands"]["on"] and seen["stands"]["times"] == began, f"nor does he who stands: {seen}")
    stage.expect(seen["crouches"]["on"] and seen["crouches"]["times"] == began + 1, f"a crouch is the turbo, once: {seen}")
    stage.expect(not seen["stands again"]["on"] and seen["stands again"]["times"] == began + 1, f"and standing up ends it: {seen}")
