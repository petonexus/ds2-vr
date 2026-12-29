from care_trial import by_buttons, cared


def trial(stage):
    """The game's care action by its own buttons, without the hands at the pod: it begins, goes on to the rocking, counts and ends. Scene slope-2."""
    with cared(stage) as seen:
        by_buttons(stage, seen)
