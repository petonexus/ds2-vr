from placement_commit import run_placement_case


def trial(stage):
    """In a named save copy, spend one anchor, move and pause on its rope, then exit."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place")
