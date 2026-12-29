from placement_commit import run_placement_case
from placement_trial import PCC_MODELS


def trial(stage):
    """Place the offered PCC post and verify its native entity and one spend in a named save copy."""
    run_placement_case(stage, PCC_MODELS, "PCC", 3, "place", project=341)
