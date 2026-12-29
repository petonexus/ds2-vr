import math

SIDES = ("left", "right")


def hands(stage, *pressed):
    """Presses only this. Gives what the game says each hand holds, and how many centimetres its fingertips are from the animation's."""
    stage.sim("input clear", *pressed)
    stage.pause(1.2)
    now = stage.ask("arms")
    if not (now.get("held") and now.get("written")):
        stage.broken("not on foot: the game says nothing about the hands")

    def reach(pose, side):
        return [100 * math.dist(tip["model"], pose["joints"][f"{side}_wrist"]["model"]) for tip in pose["fingertips"][side].values()]
    off = {side: round(max(abs(a - b) for a, b in zip(reach(now["last"], side), reach(now["written"], side))), 2) for side in SIDES}
    return {side: now["held"][side] for side in SIDES}, off, now["held"]["flags"]


def trial(stage):
    """Both grips hold the straps and both hands take the game's fingers; one grip, or none, leaves them the player's. Scene slope."""
    held, _, _ = hands(stage)
    stage.expect(not any(held.values()), f"empty hands are the player's ({held})")
    stage.look("empty")
    held, off, _ = hands(stage, "grip l 1")
    stage.expect(not any(held.values()) and off["left"] > 3, f"one grip closes a fist of the player's ({held}, {off} cm)")
    stage.look("fist", moved="empty")
    held, off, flags = hands(stage, "grip l 1", "grip r 1")
    stage.note(straps=off, flags=flags)
    if not any(held.values()):
        stage.unknown("the game held no strap: nothing on the back?")
    stage.expect(all(held.values()) and max(off.values()) < 0.3, f"both hands have the game's fingers on the straps ({held}, {off} cm)")
    stage.look("straps", moved="fist")
    held, off, _ = hands(stage)
    stage.expect(not any(held.values()) and max(off.values()) > 0.3, f"and are the player's again ({held}, {off} cm)")
    stage.look("let_go")
