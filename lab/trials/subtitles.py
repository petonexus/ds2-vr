def trial(stage):
    """The game's subtitles show on a small panel below the view while it writes some, and nothing stands there otherwise."""
    status = lambda: stage.ask("vr", "status")
    stage.until("both eyes", lambda: status()["state"] == "eyes", 30)
    stage.until("the interface to reach the mod", lambda: status()["hud_copies"] > 0, 5)
    stage.until("a verdict on the subtitles' part", lambda: status()["subtitles"] != "unknown", 5)
    end = stage.clock() + 60
    while status()["subtitles"] != "text" and stage.clock() < end:
        stage.expect(status()["subtitles_light"] == 0, "no panel stands below the view while the game writes nothing there")
        stage.pause(0.5)
    if status()["subtitles"] != "text":
        stage.unknown("no subtitle came within a minute in this scene")
    stage.until("the subtitles to come up", lambda: status()["subtitles_light"] == 1, 2)
    before = status()["subtitle_frames"]
    stage.look("subtitles")  # it may show the story's text: the pictures stay with the evidence
    stage.expect(status()["subtitle_frames"] > before, "the panel is drawn in the frames that show the subtitles")
