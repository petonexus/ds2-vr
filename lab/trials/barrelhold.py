from barrel_trial import SIDES, check, draw, hold


def trial(stage):
    """A left hand that closes on the barrel of model 158 from above or from the left holds it there, and the aim moves only with it."""
    if stage.context.get("scene") != "slope-2":
        stage.broken("the rifle of this trial is carried in slope-2")
    rows, selection = {}, None
    stage.note(rows=rows)
    try:
        selection = draw(stage)
        for name in SIDES:
            rows[name] = hold(stage, name)
        for name, row in rows.items():
            check(stage, name, row)
    finally:
        try:
            stage.sim("input clear")
            stage.head()
            if selection:
                selection.restore()
        finally:
            stage.sim("input clear")
            stage.weapon(False)
