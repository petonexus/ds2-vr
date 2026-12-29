from ladder_trial import ladder_step
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """Place one ladder in the private copy and use the displayed ladder action to test a right-handed pull."""
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=ladder_step)
    finally:
        stage.head()
        stage.hands()
