from stage import AimedShots
from ammo_trial import magazine_draws


def trial(stage):
    """Capture a spare during a cancelled lift. Repeat without a blocking capture, reload and fire again. Scene slope-2."""
    try:
        gun = AimedShots(stage, left=(-.24, 1.02, -.1, 0, 0, 0), right=(.1, 1.5, -.42, 0, 90, 0))
        first = gun.fire()
        if stage.ask("gun", "magazine").get("drum") is True:
            stage.unknown("a revolver is in the hand: it has no spare to show, and its reload needs another trial")
        stage.head(pitch=-38)
        stage.pause(.35)
        prior = magazine_draws(stage)
        stage.note(before=first, prior_draws=prior)
        for capture in (True, False):
            stage.sim("grip l 1"), stage.pause(.2)
            start = stage.clock()
            for i in range(1, 9 if capture else 13):
                t = i / 12
                stage.sim(f"hand l grip pose {-.24+.28*t:.4f} {1.02+.32*t:.4f} {-.1-.32*t:.4f} {40*t:.1f} {90*t:.1f} 0")
            stage.pause(.09)
            stage.expect(gun.read(first)["gun"]["state"] == 4, "keep aiming with the grip closed")
            if capture:
                stage.picture("spare-in-hand", full=True)
                magazine_draws(stage, prior)
                stage.sim("grip l 0", "hand l grip pose -0.24 1.02 -0.1 0 0 0")
                stage.pause(.45)
                stage.expect(gun.read(first)["gun"]["state"] == 4, "a partial lift never reloads")
        stage.note(lift_ms=round(1000 * (stage.clock() - start)), seat_draws=magazine_draws(stage))
        release = stage.clock()
        stage.sim("grip l 0")
        gun.wait(8, "reload on release", 3, first)
        stage.head()
        stage.pause(.7)
        gun.wait(4, "aimed after reload", 6, first)
        stage.note(reload_ms=round(1000 * (stage.clock() - release)), after=gun.fire(first))
        stage.look("aimed")
    finally:
        try:
            stage.head()
            stage.sim("input clear")
        finally:
            stage.weapon(False)
