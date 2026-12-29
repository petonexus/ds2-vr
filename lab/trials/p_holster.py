from human_motion import Person

# Metres from the floor under eyes at 1.7 m: the zone of core::HipDraw, a gun held ahead, and the end of the pull.
HIP, AIM, UP = (.28, .98, 0, -8, 0, 0), (.14, 1.42, -.42, 0, 0, 0), (.24, 1.32, -.30, 0, 20, 0)
KEEPS = (("open arm lowered", 2.5, dict(r=HIP)), ("held ahead", 1.3, dict(r=AIM, fist_r=(1, 0))), ("opened ahead", .3, dict(fist_r=(0, 0))),
         ("and lowered", 1.5, dict(r=HIP)), ("held ahead again", .8, dict(r=AIM, fist_r=(1, 0))), ("closed at the hip", 1.2, dict(r=HIP)))


def trial(stage):
    """A gun brought to the right hip goes away as the hand opens, a pull draws it at once and later, and a hanging open arm keeps it. Scene slope-2."""
    rows, person = [], Person(stage, 7)
    stage.note(hip=rows)

    def act(name, seconds, **to):
        """Moves, and writes down whether the D-pad right went out meanwhile and how the game has the gun afterwards."""
        pressed = []
        def look(t):
            if t >= .04 * len(pressed) or t >= seconds:
                pressed.append(bool(stage.ask("pad", "status")["buttons"] & 8))  # the D-pad right
        person.act(seconds, watch=look, **to)
        rows.append(dict(name=name, pressed=any(pressed), gun=(stage.ask("gun").get("gun") or {}).get("state") or 0))
        return rows[-1]

    def pull(name):
        """One pull. The game is asked nothing under way: that holds the simulated hand up, and a hand that jumps draws nothing."""
        person.act(.14, fist_r=(1, 0), close=.06)
        person.act(.55, r=UP)
        torn = person.gap > .075 or person.step > .12  # what core::HipDraw takes for a hand that was lost
        act(name, 1.2)["gun"] or torn and stage.unknown("the bench held the hand up in the pull")
        stage.expect(rows[-1]["gun"], f"{name}: the pull out of the hip draws the gun: {rows[-1]}")
    try:
        stage.weapon(True) or stage.unknown("the game drew no weapon")
        for name, seconds, to in KEEPS:
            stage.expect(act(name, seconds, **to)["gun"] and not rows[-1]["pressed"], f"{name}: the gun stays in the hand: {rows[-1]}")
        stage.expect(act("opens at the hip", .2, fist_r=(0, 0))["pressed"], f"the hand that opens at the hip presses D-pad right: {rows[-1]}")
        for name in ("at once", "later"):
            pull(name)
            stage.look("drawn-" + name.replace(" ", "-"))
            act("back at the hip", 1.2, r=HIP)
            stage.expect(not act("opens again", 3.2, fist_r=(0, 0))["gun"], f"the gun is away: {rows[-1]}")
            stage.look("away-" + name.replace(" ", "-"))
    finally:
        stage.sim("input clear")
        stage.weapon(False)
