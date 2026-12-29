import math

from stage import REST

PALMS = 0.06  # each wrist lies 3 cm outside its palm (kDepth in src/ds2/arm_retarget.cpp)


def wrists(stage):
    """Where the game put each wrist, or None for a hand it does not draw."""
    now = (stage.ask("arms").get("retarget") or {}).get("current") or {}
    return {side: (now.get(side) or {}).get("wrist") for side in ("left", "right")}


def moved(a, b):
    return math.dist(a, b) if a and b else 0


def trial(stage):
    """Both hands move and turn with the controllers, one is lost, and it comes back."""
    stage.look("rest")
    rest = wrists(stage)
    if not all(rest.values()):
        stage.broken(f"not on foot: the game draws no hands at rest ({rest})")
    asked, apart = math.dist(REST["l"][:3], REST["r"][:3]) + PALMS, math.dist(rest["left"], rest["right"])
    stage.expect(abs(apart - asked) < 0.04, f"the wrists should be {asked * 100:.0f} cm apart, and are {apart * 100:.0f} cm")
    to = {"left": (-0.3, 1.5, -0.3, 0, 70, 0), "right": (0.3, 1.5, -0.3, 0, 70, 0)}  # turned as at rest, and within reach
    stage.hands(**to)
    stage.until("both wrists to follow the hands", lambda: all(
        moved(rest[side], wrists(stage)[side]) > 0.1 for side in rest), 5)
    stage.look("moved", moved="rest")
    now = wrists(stage)
    for side, at_rest in zip(("left", "right"), (REST["l"], REST["r"])):
        asked, went = math.dist(at_rest[:3], to[side][:3]), moved(rest[side], now[side])
        stage.expect(abs(went - asked) < 0.04, f"the {side} hand moved {asked * 100:.0f} cm and its wrist {went * 100:.0f} cm")
    stage.hands(left=(-0.17, 1.5, -0.42, 0, 90, -90), right=(0.17, 1.5, -0.42, 0, 90, 90))  # palms down, then turned
    stage.look("turned", moved="moved")
    stage.hands(left=None)
    stage.until("the lost hand to go", lambda: wrists(stage)["left"] is None, 5)
    stage.expect(wrists(stage)["right"], "the other hand stays")
    stage.look("lost", moved="turned")
    stage.hands()
    stage.until("the hand to come back", lambda: all(wrists(stage).values()), 5)
    stage.look("back", moved="lost")
