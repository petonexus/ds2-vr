from care_trial import cared, follows, hold, let_go, rock, take


def trial(stage):
    """Both hands hold the base of the pod: the game's care action begins, the hands rock it, and the view stays where it is. Scene slope-2."""
    with cared(stage) as seen:
        take(stage, seen)
        hold(stage, seen)
        follows(stage, seen)
        rock(stage, seen)
        let_go(stage, seen)
