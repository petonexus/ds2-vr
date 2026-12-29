from placement_commit import run_placement_case
from rope_trial import walk_created_rope


def trial(stage):
    """Spend one anchor and walk sideways on the exact new rope in the private copy."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place", rope_motion=walk_created_rope)
