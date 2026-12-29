from both_hands_trial import since_the_wheel
from wheel_trial import Pointing


def trial(stage):
    """The right grip takes a ladder from the wheel and holds on. The left hand closes on it: that shows it, and lays nothing. Scene slope-2."""
    wheel = Pointing(stage)
    if wheel.held():
        stage.broken("start on foot with empty hands")
    for name in ("ladder.both", "ladder.left"):
        stage.ask("set", name, "1")
    try:
        since_the_wheel(stage, wheel)
    finally:
        stage.sim("grip l 0", "grip r 0")
        wheel.leave()
        wheel.stow()
