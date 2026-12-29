from news_trial import corner


def trial(stage):
    """The game's notices show in the corner in first person and leave the line, and the setting turns them off. On foot, on a copy. DS2VR_TRIAL_PLACES as for wayback."""
    stage.context["restore_private_scene"] = True  # what the trial made the game say stays in its list
    corner(stage)
