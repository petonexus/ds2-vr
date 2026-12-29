from given_gun import drawn, given_back, put_back, wheel_of
from scope_picture import seen

GUNS = (39, 44, 36, 70)  # a handgun, a machine gun, a shotgun and a rocket launcher
AHEAD = (.08, 1.34, -.10, 0, 90, 0)


def pull(stage, wheel, model):
    if not drawn(stage, wheel, model):
        return dict(model=model, offered=False)
    stage.hands(right=AHEAD)
    stage.sim("trigger l 1")
    stage.pause(1)
    before = seen(stage)
    stage.sim("trigger r 1")
    stage.pause(.15)
    stage.sim("trigger r 0")
    stage.pause(.6)
    after = seen(stage)
    stage.look(f"gun-{model}")
    stage.sim("trigger l 0")
    row = {key: (after[key] or 0) - (before[key] or 0) for key in ("shots", "own", "felt", "rounds")}
    return dict(model=model, offered=True, gun=before["gun"], peak=after["peak"], **row)


def trial(stage):
    """One pull with a gun of each kind, made by the game on a save copy: the mod counts the shot and the right hand feels it."""
    wheel, rows = wheel_of(stage), []
    try:
        for model in GUNS:
            stage.note(shots=rows.append(pull(stage, wheel, model)) or rows)
        stage.expect(all(row["offered"] for row in rows), "the game makes them")
        stage.expect(all(row["shots"] > 0 for row in rows), "each pull counts")
        # The mod's own pulse has .9 (core::kShot). The game's faint one, which goes on while he aims, has less: a count alone says nothing.
        stage.expect(all(row["felt"] > 0 and (row["peak"] or 0) > .85 for row in rows), "and the hand feels each")
    finally:
        put_back(stage)
    given_back(stage)
