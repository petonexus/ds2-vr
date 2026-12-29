def trial(stage):
    """Y draws, grip and Y select another item, Y puts it away and recalls that item without leaving VR. Scene slope."""
    def gun():
        return stage.ask("gun").get("gun") or {}

    def tap(cycle=False):
        stage.sim(f"grip l {int(cycle)}")
        stage.pause(0.35)
        stage.sim("btn y press 170")
        stage.pause(0.55)
        stage.sim("grip l 0")
        stage.pause(1)
        for _ in range(40):  # up to four more seconds for a cold draw
            current = gun()
            if current.get("state") not in (1, 9):
                return current
            stage.pause(0.1)
        return gun()

    if gun():
        stage.broken("start with empty hands")
    first = {}
    try:
        first = tap()
        stage.note(first=first)
        stage.expect(first.get("state") in (2, 4), f"Y draws a carried item: {first}")
        other = tap(True)
        stage.note(other=other)
        stage.expect(other.get("state") in (2, 4) and other.get("id") != first.get("id"), f"grip and Y select a different item: {other}")
        stage.expect(not tap(), "Y puts the selected item away")
        again = tap()
        stage.note(again=again)
        stage.expect(again.get("id") == other.get("id") and again.get("state") in (2, 4), f"Y recalls the selected item: {again}")
    finally:
        stage.sim("input clear")
        # Return to the original choice when it is still carried, then leave the hands empty.
        for _ in range(12):
            if not gun() or gun().get("id") == first.get("id"):
                break
            tap(True)
        if gun() and tap():
            stage.broken("a final Y tap did not put the item away")
