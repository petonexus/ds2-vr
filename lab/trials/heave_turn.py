from cargo_flight import swing_series
from cargo_lane import prepare_cargo_lane


def trial(stage):
    """Compare matched straight and opposite-turn releases without the separate stationary case or competitor."""
    try:
        prepare_cargo_lane(stage)
        swing_series(stage, competing=False)
    finally:
        stage.sim("input clear")
        stage.hands()
