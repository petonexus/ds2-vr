from stage import AimedShots


def trial(stage):
    """A tap of right B while aiming reloads the same weapon between two shots in first person. Scene slope-2."""
    try:
        gun = AimedShots(stage, right=(0.1, 1.4, -0.4, 0, 90, 0))
        first = gun.fire()
        start = stage.clock()
        stage.sim("btn b press 150")
        gun.wait(8, "reloading after B", 3, first)
        stage.pause(0.7)
        gun.wait(4, "the aim back after reloading", 6, first)
        stage.note(reload_ms=round(1000 * (stage.clock() - start)), before=first)
        stage.note(after=gun.fire(first))
        stage.look("aimed")
    finally:
        try:
            stage.sim("input clear")
        finally:
            stage.weapon(False)
