import math

WAYS = {"up": (0, 1, 1), "down": (0, -1, 2), "left": (-1, 0, 4), "right": (1, 0, 8), "right and up": (1, 0.8, 8)}  # a push, and its D-pad bit
EARS = {"left": (-0.14, 1.66, 0.07, 0, 70, 0), "right": (0.14, 1.66, 0.07, 0, 70, 0)}  # a grip beside each ear of the head at 1.7 m


def trial(stage):
    """The right hand at its ear turns its own stick into the D-pad while the left stick keeps walking. The left hand at its ear changes neither stick, and away from the ears they walk and turn as before."""
    def facing():
        frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
        return math.degrees(math.atan2(-frame[23], frame[24]))  # which way the body faces, to the left

    def reads(what, dpad=0, walks=False, turns=False):
        stage.pause(0.6)
        pad, now = stage.ask("pad", "status"), facing()
        seen = {"dpad": pad["buttons"] & 15, "walks": abs(pad["ly"]) > 10000, "turns": abs(math.remainder(now - before[0], 360)) > 20}
        wanted, before[0] = {"dpad": dpad, "walks": walks, "turns": turns}, now
        stage.note(**{what.replace(" ", "_"): seen})
        stage.expect(seen == wanted, f"{what}: the game reads {seen}, and should read {wanted}")

    def step(what, pause=0, left=None, right=None, hands=None, **wanted):
        [stage.stick(*push, side) for push, side in ((left, "l"), (right, "r")) if push]
        if hands is not None:
            stage.hands(**hands)
        stage.pause(pause)
        what and reads(what, **wanted)

    stage.ask("path", "start")
    stage.pause(0.5)
    before = [facing()]
    step("away from the ears the sticks walk and turn", left=(0, 1), right=(1, 0), walks=True, turns=True)
    step("", .3, left=(0, 0), right=(0, 0), hands={"left": EARS["left"]})
    step("up at the left ear", left=(0, 1), walks=True)
    step("leaving the left ear with the stick still pushed", hands={}, walks=True)
    step("", .3, left=(0, 0), hands={"right": EARS["right"]})
    for way, (x, y, button) in WAYS.items():
        step(f"{way} at the right ear", right=(x, y), dpad=button)
    step("the left stick up with the right hand at its ear", left=(0, 1), right=(0, 1), dpad=1, walks=True)
    step("right again at the right ear", left=(0, 0), right=(1, 0), dpad=8)
    step("leaving the right ear with the stick still pushed", hands={})
    step("", right=(0, 0))
    step("a new push away from the ear", right=(1, 0), turns=True)
    stage.look("end")
