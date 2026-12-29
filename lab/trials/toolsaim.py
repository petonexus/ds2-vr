from placement_trial import placement


def trial(stage):
    """Require a hand-driven native ladder preview, then cancel without pressing RT."""
    placement(stage, require_hand=True)
