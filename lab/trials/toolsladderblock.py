from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """Verify a ladder refusal from the native preview gate in a named save copy."""
    run_placement_case(stage, LADDER_MODELS, "ladder", 10, "blocked")
