from watch_trial import FarMark


def trial(stage):
    """In the circle that the wheel opens, a pull of the trigger puts the game's own mark on what is in the middle and the circle stays; X closes it as before, and the marks show over the view for a few seconds. Whether his own is among them, somebody reads in the pictures. Scene slope-2."""
    stage.context["restore_private_scene"] = True  # a mark stays in the world
    stage.ask("set", "idea.mark", "1")
    far = FarMark(stage)
    stage.ask("path", "start")
    try:
        stage.pause(4)  # a scene that has just come up is not all there yet
        far.opens()
        first = far.pulls("mark-ahead", 0, -10)
        far.turned(first, far.pulls("mark-aside", -8, -10), 8)
        stage.press("x", 150)
        far.actions.is_shut("far")
        stage.expect(not far.says()["open"] and not far.actions.wheel.held(), "X closes the circle and does nothing else")
        far.shows()
    finally:
        stage.ask("path", "stop")
        far.actions.rest()
