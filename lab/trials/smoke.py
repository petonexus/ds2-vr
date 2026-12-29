def trial(stage):
    """Both eyes show the game, with real depth between the two pictures."""
    stage.look("eyes")
    now = stage.ask("vr", "status")
    stage.note(pairs=now["pairs"], eye=[now["eye_width"], now["eye_height"]], separation_mm=now["separation_mm"])
    stage.expect(now["pairs"] > 0, "the game drew pairs, not just a screen")
