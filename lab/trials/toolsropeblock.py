from placement_commit import run_placement_case


def trial(stage):
    """Observe whether the native game refuses an anchor attempt with restriction bits set."""
    run_placement_case(stage, {109, 110, 111}, "climbing anchor", 11, "blocked")
