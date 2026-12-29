import world_trial


def trial(stage):
    """Which structures stand near this saved place, from the game's own list: watchtower, catapult, zipline, fixed gun, search light. Any scene; it only reads."""
    stage.note(wanted=world_trial.standing(stage))
