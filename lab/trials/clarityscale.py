from clarity_runs import SCALE_SWEEP, capture_series


def trial(stage):
    """Compare two locally bracketed visits to 65% and 70% DLSS at fixed 65% sharpness."""
    capture_series(stage, SCALE_SWEEP)
