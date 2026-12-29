import gate_trial as gate


def trial(stage):
    """The places that the game keeps for the marks of the current mission, and a picture in which it draws its own. Scene open-ground, then slope-2."""
    stage.head()
    stage.hands()
    stage.pause(4)  # a scene that has just come up is not all there yet
    goal = gate.goal_marks(stage)
    stage.note(goal=goal)
    stage.ask("path", "start")
    try:
        gate.marks(stage, True)
        record = stage.picture("marks", full=True)
        for mark in goal.get("marks", []):
            mark["pixel"] = gate.pixel(stage, mark["place"], record)  # where to look for it in marks_left.png
        gate.marks(stage, False)
    finally:
        stage.ask("path", "stop")
    if goal["answer"] == "not answered":
        stage.unknown(f"the marks of the current mission cannot be told: {goal['why']}")
