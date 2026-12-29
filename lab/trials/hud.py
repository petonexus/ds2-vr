from pathlib import Path


def save(stage, name):
    """One picture of the interface, moved into the evidence: it may show the story's text, so it stays in the lab."""
    saved = stage.ask("hud", "save", name)
    stage.expect(saved["ok"], f"the interface can be had while both eyes are drawn: {saved.get('why')}")
    picture = Path(saved["path"])
    (stage.folder / f"{name}.png").write_bytes(picture.read_bytes())
    picture.unlink()
    return saved


def trial(stage):
    """Pictures of the whole interface the game draws, standing and walking, kept with the evidence alone.

    They show where the subtitles and the wrist's parts are."""
    stage.until("both eyes", lambda: stage.ask("vr", "status")["state"] == "eyes", 30)
    saved = save(stage, "hud")
    stage.stick(0, 1)
    stage.pause(1.5)
    save(stage, "hud_walking")
    stage.stick(0, 0)
    stage.note(hud={key: saved[key] for key in ("width", "height", "format", "state")})
    stage.expect(saved["width"] >= 640 and saved["height"] >= 360, "the interface is as big as a screen")
    stage.look("world")
