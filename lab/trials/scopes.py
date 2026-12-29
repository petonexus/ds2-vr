from given_gun import drawn, given_back, put_back, wheel_of
from scope_picture import is_scope, measure, seen

SNIPERS, AHEAD = (24, 26, 27), (.08, 1.34, -.10, 0, 84, 0)  # the game makes no 25


def one(stage, wheel, model):
    if not drawn(stage, wheel, model):
        return dict(model=model, offered=False)
    stage.hands(right=AHEAD)
    stage.pause(1)
    before = seen(stage)
    stage.sim("grip r 1")
    stage.pause(1.5)
    row = dict(model=model, offered=True, picture=measure(stage, f"open-{model}"))
    stage.sim("trigger r 1")
    stage.pause(.12)
    stage.sim("trigger r 0")
    stage.pause(.5)
    fired = seen(stage)
    stage.sim("grip r 0")
    stage.pause(.8)
    left = seen(stage)["frames"]
    stage.pause(.5)
    return row | {"fired": fired["shots"] - before["shots"], "open": fired["frames"] - before["frames"], "after": seen(stage)["frames"] - left}


def trial(stage):
    """Each sniper rifle that the game makes on a save copy: only the circle on black, one shot, and gone as it is lowered."""
    wheel, rows = wheel_of(stage), []
    try:
        for model in SNIPERS:
            stage.note(rifles=rows.append(one(stage, wheel, model)) or rows)
        stage.expect(all(row["offered"] for row in rows), "the game makes them")
        stage.expect(all(row["open"] > 30 and is_scope(row["picture"]) for row in rows), "one round picture, black around it, in both eyes")
        stage.expect(all(row["fired"] == 1 and not row["after"] for row in rows), "one pull is one shot, and the open hand ends the circle")
    finally:
        put_back(stage)
    given_back(stage)
