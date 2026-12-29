from placement_commit import run_placement_case
from rope_trial import pull_created_rope


def trial(stage):
    """Spend one anchor, then climb the new rope with the stick and hand over hand in the private copy."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place", rope_motion=pull_created_rope)
