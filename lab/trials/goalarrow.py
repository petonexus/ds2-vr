from watch_trial import Goal


def trial(stage):
    """The arrow beside the goal on the watch points to the game's own mark of the first task, whichever way he is turned, and the metres are the way to it. Scene open-ground, then slope-2."""
    stage.head()
    stage.hands()
    stage.pause(4)  # a scene that has just come up is not all there yet
    goal = Goal(stage)
    stage.ask("path", "start")
    try:
        for yaw in (0, 50, -70):
            goal.reads(yaw)
    finally:
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
    if not goal.marks:
        stage.unknown("the first task has no place in this scene: the arrow stays away, as it should, and its direction was not seen")
