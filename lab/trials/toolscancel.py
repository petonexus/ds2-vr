from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """Release LT at a valid ladder preview as RT is pressed and verify cancellation without a spend."""
    run_placement_case(stage, LADDER_MODELS, "ladder", 10, "cancel")
