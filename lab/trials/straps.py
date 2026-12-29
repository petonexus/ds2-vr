def trial(stage):
    """Both grips take the straps, at rest and walking, and the right stick pushed down crouches with the view."""
    def wrists():
        joints = (stage.ask("arms").get("last") or {}).get("joints") or {}
        return [round(joints[f"{side}_wrist"]["model"][2], 2) for side in ("left", "right")] if joints else [0, 0]

    def height():
        frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
        return round(frame[13] - frame[22], 2)

    def held(what, yes):  # the game's own pose of the arms, before ours: a strap is at the height of the chest
        stage.pause(0.9)
        now = wrists()
        stage.note(**{what: now})
        stage.expect(all((z > 1.1) == yes for z in now), f"{what}: the wrists of the game's pose are at {now} m")

    stage.ask("path", "start")
    stage.pause(0.5)
    held("hands free", False)
    stage.sim("grip r 1")
    held("one grip", False)
    stage.sim("grip l 1")
    held("both grips", True)
    stage.stick(0, 0.6)
    held("both grips walking", True)
    stage.sim("stick l 0 0", "grip l 0", "grip r 0")
    held("let go", False)
    standing = height()
    for what, low in ("down", True), ("up", False):
        stage.stick(0, -1, side="r")
        stage.pause(0.2)
        stage.stick(0, 0, side="r")
        stage.pause(2)
        stage.note(**{what: height()})
        stage.expect((height() < standing - 0.3) == low, f"{what}: the eyes are at {height()} m, and at {standing} standing")
    stage.look("end")
