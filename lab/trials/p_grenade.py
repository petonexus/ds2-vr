from cargo_flight import prepare
from human_grenade import Thrower


def trial(stage):
    """The right grip readies a grenade, opening it cancels, the trigger throws one, and it flies where the hand points. Scene slope-2."""
    prepare(stage)
    thrower = Thrower(stage)
    stage.ask("path", "start")
    try:
        thrower.ready()
        thrower.throw("opened again", 0, 0, pull=False)
        thrower.throw("to the left of the look", 28, -12)
        thrower.throw("to the right of the look", -20, 15)
        thrower.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        thrower.wheel.stow()
