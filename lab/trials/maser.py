from given_gun import charged, drawn, given_back, put_back, wheel_of

MASER, BOLA, AHEAD = 59, 55, (.08, 1.34, -.10, 20, 90, 0)
# The grip, and how many seconds the trigger is held. The maser takes 2 s to fill and has 16 rounds, the bola gun fires any share and has one round.
PULLS = {MASER: {"short": (1, 1), "long": (1, 3), "finger": (0, 3)}, BOLA: {"part": (0, 1)}}


def trial(stage):
    """The guns that charge: the held trigger gathers, each full charge is one shot as the finger opens, a short pull of the maser is none."""
    wheel, rows = wheel_of(stage), {}
    try:
        for model, pulls in PULLS.items():
            stage.expect(drawn(stage, wheel, model), f"the game makes gun {model}")
            stage.head(0, -20), stage.hands(right=AHEAD), stage.pause(1)
            for name, how in pulls.items():
                rows[name] = charged(stage, model, name, *how)
                stage.note(pulls=rows)
        stage.expect(all(row["states"][0] == 5 and not row["early"] for row in rows.values()), f"the held trigger goes on charging ({rows})")
        stage.expect(not rows["short"]["spent"] and 6 not in rows["short"]["states"], f"half a charge of the maser stays in the gun ({rows})")
        stage.expect(all(rows[name]["spent"] for name in ("long", "finger", "part")), f"letting go fires, with the grip and without it ({rows})")
        stage.expect(rows["long"]["spent"] == rows["finger"]["spent"] and rows["part"]["spent"] == 1 and all(
            row["states"].count(6) < 2 and 5 not in row["states"][1:] for row in rows.values()), f"one release is one shot ({rows})")
        if unread := [name for name, row in rows.items() if row["early"] is None]:
            stage.unknown(f"no count at the end of the hold of {', '.join(unread)}: whether it fired early is not known")
    finally:
        put_back(stage)
    given_back(stage)
