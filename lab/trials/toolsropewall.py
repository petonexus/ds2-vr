from placement_commit import run_placement_case
from rope_trial import pull_created_wall


def trial(stage):
    """Spend one anchor, walk over an edge on its rope, then climb the wall with the stick and hand over hand."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place", rope_motion=pull_created_wall)
