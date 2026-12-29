from news_trial import aimed


def trial(stage):
    """A notice of the game that comes while a gun is aimed waits, and shows once the gun is down. On foot, on a copy. DS2VR_TRIAL_PLACES as for wayback."""
    stage.context["restore_private_scene"] = True  # what the trial made the game say stays in its list
    aimed(stage)
