import math


def seen(stage):
    """Whether the look-around flag of the game's first person is up (bit 2 of its action flags), and how far the game's
    camera stands from the body."""
    stage.ask("arms", "start")
    stage.pause(0.6)
    flags = (stage.ask("arms").get("held") or {}).get("flags", "").split()
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    return (int(flags[0], 16) & 4 != 0) if flags else None, round(math.dist(frame[2:4], frame[20:22]), 2)


def trial(stage):
    """Turning VR off gives the game its own camera back, with the look-around flag of its first person down."""
    stage.ask("path", "start")
    on = seen(stage)
    stage.ask("vr", "off")
    stage.until("VR off", lambda: stage.ask("vr", "status")["state"] == "off", 10)
    stage.pause(1.5)
    off = seen(stage)
    stage.ask("path", "stop")
    stage.note(on=on, off=off)
    on[0] is not None or stage.unknown("the game's action flags could not be read through `arms`")
    stage.expect(not off[0], f"the look-around flag is down once VR is off: up {on[0]} before, {off[0]} after")
    stage.expect(off[1] > 1, f"the game's camera stands back from the body, as in third person: {off[1]} m")
