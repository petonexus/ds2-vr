from placement_commit import run_placement_case
from placement_trial import PCC_MODELS


def trial(stage):
    """Verify that the native post refuses one RT action at a restricted preview without spending a PCC."""
    run_placement_case(stage, PCC_MODELS, "PCC", 3, "blocked", project=341)
