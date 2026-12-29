from placement_trial import run_pcc_trial


def trial(stage):
    """Cycle a settled native PCC preview with X and preserve the carried copies."""
    run_pcc_trial(stage, shortcut=True)
