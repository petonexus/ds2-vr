import sign_trial


def trial(stage):
    """Whether the game's own list of signs opens with D-pad down held, in first person and on the flat screen, and what stands in it. It reads only and places nothing.

    A scene on foot with empty hands. DS2VR_TRIAL_PLACES=<file of the lab with the places of the game>."""
    sign_trial.run(stage)
