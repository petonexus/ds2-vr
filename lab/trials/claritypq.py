from clarity_runs import PQ_SWEEP, capture_series


def trial(stage):
    """Collect four full-size witnessed PQ looks at 60% DLSS and 65% sharpness for a shader bracket."""
    capture_series(stage, PQ_SWEEP, require_pq=True)
