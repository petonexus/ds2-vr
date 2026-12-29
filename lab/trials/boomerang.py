import boomerang_trials as boomerang


def trial(stage):
    """The game itself equips, throws and gets back the boomerang in first person, by its own triggers, and the mod reads when it is away and when it is back. Scene slope-2."""
    wheel = boomerang.BoomerangWheel(stage)
    target = wheel.candidate()
    boomerang.switched(stage, False)
    try:
        wheel.equip(target)
        stage.picture("in-the-hand")
        stage.hands(right=(.19, 1.41, -.36, 0, 90, 0))
        before = wheel.native()
        stage.note(before=before["boomerang"])
        stage.sim("trigger r 0", "trigger l 1")
        stage.until("the game to aim it", lambda: wheel.ready(target, 4), 5)
        stage.pause(.3)
        stage.sim("trigger r 1")
        stage.pause(.18)
        stage.sim("trigger r 0")
        row = boomerang.follow(stage, wheel, before, stage.pause)
        boomerang.verdict(stage, row)
        stage.sim("trigger l 0")
        stage.until("the boomerang in the hand again", lambda: wheel.ready(target, 2), 5)
        stage.picture("back-in-the-hand")
    finally:
        stage.sim("input clear")
        wheel.stow()
