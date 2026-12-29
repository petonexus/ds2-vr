from placement_commit import run_placement_case
from rope_trial import look_back_on_created_wall


def trial(stage):
    """Spend one anchor, hang on its rope at a wall, and look over both shoulders: his body gives way there and his hands stay."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place", rope_motion=look_back_on_created_wall)
