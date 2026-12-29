from given_gun import drawn, given_back, put_back, wheel_of

GUN = 64  # its shot leaves a dark cloud before the sky, 1.4 to 1.5 times thinner in the left eye (run S004)
ASIDE, AWAY = (.08, 1.34, -.10, 20, 115, 0), (-.25, 1.10, -.10, 0, 60, 0)


def trial(stage):
    """The smoke of a shot in both eyes, 0.4 s after the trigger, four times.
    The pictures are the result (smoke-VISIT and clean-VISIT): nothing here judges them, passed only says that it shot four times.
    Each eye's smoke is to be measured against its own clean picture, without rock or gun in the window.
    `small-VISIT` notes how many particles each view's small pass was given then: fewer in view 1 would be the thin smoke. Scene slope-2, a save copy."""
    wheel = wheel_of(stage)  # a round that comes down near him knocks him over: a trial that fails has its scene loaded again
    try:
        if not drawn(stage, wheel, GUN):
            stage.unknown(f"the game does not offer gun {GUN}")
        stage.head()
        stage.hands(left=AWAY, right=ASIDE)
        for visit in range(4):
            stage.pause(3)  # the smoke before is gone
            stage.picture(f"clean-{visit}", full=True)
            before = stage.ask("gun").get("shots") or 0
            stage.ask("tech29", "start")
            for side, wait in (("l", 1.2), ("r", .4)):
                stage.sim(f"trigger {side} 1"), stage.pause(wait)
            stage.note(**{f"small-{visit}": stage.ask("tech29", "stop").get("recent")})
            stage.picture(f"smoke-{visit}", full=True)
            stage.sim("trigger r 0", "trigger l 0")
            stage.expect((stage.ask("gun").get("shots") or 0) > before, f"visit {visit}: the gun fired")
    finally:
        put_back(stage)
    given_back(stage)
