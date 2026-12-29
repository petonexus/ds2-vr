from placement_commit import run_placement_case


def trial(stage):
    """Verify one native anchor unit spent and exit the same newly placed rope without attempting movement."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "place", rope_motion=False)
