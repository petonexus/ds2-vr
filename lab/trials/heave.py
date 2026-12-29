from cargo_flight import release
from cargo_lane import prepare_cargo_lane


def trial(stage):
    """A deliberate swing releases and tracks exactly one piece until it settles, on foot with cargo on the back."""
    try:
        prepare_cargo_lane(stage)
        stage.note(heave=release(stage))
    finally:
        stage.sim("input clear")
        stage.hands()
