from action_trial import BACK, CALL, Actions


def trial(stage):
    """A in the wheel reaches the Actions after the tools, and the right stick to the right opens them at once. Each tile there works, and Call or like presses View for a moment and nothing else. Scene slope-2."""
    it = Actions(stage)
    stage.hands()
    stage.pause(2)  # right after a load the game names no items for a moment, and the wheel shuts at its Actions
    try:
        it.seen["rows"] = it.open()["slots"]
        stage.picture("actions")
        it.wheel.leave()
        it.straight()
        it.wheel.leave()
        pressed = it.seen["call"] = it.choose(CALL, watch=1.2)
        stage.look("called")
        stage.expect(BACK in pressed and set(pressed) <= {0, BACK} and pressed[-1] == 0, f"the call presses View, nothing else, and lets it go: {sorted(set(pressed))}")
    finally:
        it.rest()
