from pair_flow_measure import measure_cadence, run


def trial(stage):
    """Repeat the one-minute cadence workload with a bounded per-picture host-clock trace."""
    run(stage, measure_cadence)
