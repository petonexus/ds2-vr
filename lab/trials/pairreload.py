from pair_flow_measure import measure_reload, run


def trial(stage):
    """Trace real picture timing while aiming and during a confirmed reload in slope-2."""
    run(stage, measure_reload, stow=True)
