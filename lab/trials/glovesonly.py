from perf_measure import fit


def trial(stage):
    """On foot, the gloves-only setting hides the body and leaves both hands, and off again brings the body back."""
    def gloves():
        return (stage.ask("vr", "status").get("vehicle_fade") or {}).get("gloves") or {}

    before = int((stage.ask("panel").get("fit") or {}).get("gloves_only", 0))
    center = stage.neutral_height()
    rows = {}
    try:
        for name, on in (("body", 0), ("gloves", 1), ("body_back", 0)):
            fit(stage, "gloves_only", on)
            for look, pitch, hand in (("ahead", 0, -.25), ("down", -55, -.40)):
                stage.head(pitch=pitch, y=center)
                stage.hands(left=(-.2, center + hand, -.38, 0, 45, 0), right=(.2, center + hand, -.38, 0, 45, 0))
                stage.pause(1)  # the game rebuilds what it shows of him, and the body fades
                stage.picture(f"{name}_{look}")
            rows[name] = gloves()
            stage.note(gloves=rows)
        told = rows["gloves"]
        if told.get("state") in (None, "another camera", "not on foot"):
            stage.unknown(f"the player's own view on foot: {told.get('state')}")
        stage.expect(told.get("state") == "shown" and told.get("body_hidden") is True, f"the body hidden: {told.get('state')}")
        kept = [part.get("side") for part in told.get("fingers", []) if part.get("kept") and part.get("shown")]
        stage.expect("both" in kept or {"left", "right"} <= set(kept), f"fingers of both hands left in sight: {kept}")
        stage.expect(not rows["body_back"].get("body_hidden"), "the body back once it is off")
    finally:
        fit(stage, "gloves_only", before)
        stage.head(y=center)
        stage.hands()
