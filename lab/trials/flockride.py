from flock_trial import run


def trial(stage):
    """Scene flock. Ride, look ahead, turn aside, then look back at fixed settings. Check presence in each picture.
    A separate pass can set DS2VR_TRIAL_TECH29=1 for item counts or DS2VR_TRIAL_FLAT=1 for a flat view with the mod loaded."""
    run(stage)
