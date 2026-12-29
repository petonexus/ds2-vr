from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """In a named save copy, spend one ladder and verify its native creation."""
    run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place")
