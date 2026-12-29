"""The right stick held down in a truck or on a motorcycle: the game's Fire, and what the guns of that vehicle do then (issue 185)."""
import math

RB = 0x200
HOLD = 1.0


def look(stage):
    """The pad as the game gets it, and the guns."""
    pad, guns = stage.ask("pad", "status"), stage.ask("world", "weapons")
    return {"fire": bool(pad.get("buttons", 0) & RB), "rest": [pad.get(key, 0) for key in ("lx", "ly", "rx", "ry", "lt", "rt")],
            "guns": {side: guns.get(side) for side in ("left", "right")}, "shots": stage.ask("gun").get("shots")}


def over(stage, seconds):
    rows, end = [], stage.clock() + seconds
    while stage.clock() < end:
        rows.append(look(stage))
        stage.pause(.05)
    return rows


def moved(rows):
    """What changed about the guns over these looks: the state, the point, the rounds that are due, the rounds that are left."""
    told = set()
    for side in ("left", "right"):
        guns = [row["guns"][side] for row in rows if row["guns"][side]]
        told |= {key for key in ("state", "aimed", "due", "loaded") if len({gun.get(key) for gun in guns}) > 1}
    return sorted(told)


def faces(stage):
    """Which way the body faces, in degrees to the left."""
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    return math.degrees(math.atan2(-frame[23], frame[24]))


def driving(stage):
    held = stage.ask("arms").get("held") or {}
    return held.get("action") == 14 and held.get("board") is False


def trial(stage):
    if not driving(stage):
        stage.broken("start in a parked truck or on a parked motorcycle")
    guns = stage.ask("world", "weapons")
    if not guns.get("ride"):
        stage.unknown("the mod does not know this vehicle for certain")
    armed = bool(guns.get("left") or guns.get("right"))
    said = {"guns": guns}
    stage.note(ride_fire=said)
    stage.ask("set", "idea.vehiclefire", "1")
    stage.ask("path", "start")
    stage.hands()
    stage.pause(.5)
    try:
        before = over(stage, .5)
        faced = faces(stage)
        stage.stick(0, -1, "r")
        stage.pause(.15)
        down = over(stage, HOLD)
        stage.look("fire-held")
        stage.stick(0, 0, "r")
        stage.pause(.15)
        after = over(stage, .5)
        turned = said["turned"] = math.remainder(faces(stage) - faced, 360)
        stage.stick(.9, -.42, "r")  # as he once looked round at the wheel, S009
        stage.pause(.15)
        aside = over(stage, .3)
        stage.stick(0, 0, "r")
        stage.ask("set", "idea.vehiclefire", "0")
        stage.stick(0, -1, "r")
        stage.pause(.15)
        off = over(stage, .3)
    finally:
        stage.stick(0, 0, "r")
        stage.ask("set", "idea.vehiclefire", "0")
        stage.ask("path", "stop")
    said |= {"changed_before": moved(before), "changed_down": moved(before + down), "shots": [before[0]["shots"], after[-1]["shots"]],
             "down": down[len(down) // 2]}
    stage.expect(all(row["fire"] for row in down), "Fire is down as long as the stick is")
    stage.expect(not any(row["fire"] for row in before + after + aside + off), "and only then: not after it, not in a turn, not when it is off")
    stage.expect(all(row["rest"] == before[-1]["rest"] for row in down), "no stick and no pedal goes with it")
    stage.expect(abs(turned) < 3, f"and nobody turns: {turned}")
    stage.expect(driving(stage), "he is still in the vehicle")
    if not armed:
        stage.unknown("the button gets there, but this vehicle carries no gun: whether the game fires is still not known")
    new = set(said["changed_down"]) - set(said["changed_before"])
    stage.expect(new or said["shots"][0] != said["shots"][1], "the gun answers the button: its state, its point or its rounds")
