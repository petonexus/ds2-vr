from cargo_flight import release, swing_series
from cargo_lane import prepare_cargo_lane


def trial(stage):
    """Compare a stationary release and three matched swings beside loose cargo, starting with four matched pieces on the back."""
    try:
        prepare_cargo_lane(stage)
        stationary = release(stage, throwing=False)
        stage.note(stationary=stationary)
        swing_series(stage, competing=True)
    finally:
        stage.sim("input clear")
        stage.hands()
