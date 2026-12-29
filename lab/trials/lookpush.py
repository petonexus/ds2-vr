from watch_trial import FarMark


def trial(stage):
    """Both open hands before the eyes, moved forward twice, open the circle of Look far; once does not, and X closes it. Slope-2, empty hands."""
    far = FarMark(stage)
    stage.ask("set", "idea.farhands", "1")
    try:
        stage.pause(2)
        stage.expect(not far.by_hands(1), "one move forward opens nothing")
        stage.pause(2.5)
        stage.expect(far.by_hands(2), "two moves forward open the circle")
        stage.picture("both-hands", full=True)
        stage.hands()
        stage.pause(1)
        stage.expect(far.says()["open"], "and it stays open as the hands go down")
        stage.press("x", 150)
        far.actions.is_shut("far")
        stage.ask("set", "idea.farhands", "0")
        stage.expect(not far.by_hands(2), "with the switch off the same moves open nothing")
    finally:
        stage.ask("set", "idea.farhands", "1")
        far.actions.rest()
