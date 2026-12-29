import math

KEY, LOOKS = "shoulders_lower_cm", (("ahead", 0, 0), ("down", 0, -55), ("steep", 0, -72), ("aside", 60, -30))


def measured(stage):
    """How far the shoulders are under the eyes, and where each wrist is from them, in centimetres."""
    now = (stage.ask("arms").get("retarget") or {}).get("current") or {}
    if not (now.get("left") and now.get("right")):
        stage.broken("not on foot: the game draws no arms")
    eyes, arms = now["anchor"]["eyes"], (now["left"], now["right"])
    return dict(under=round(100 * (eyes[2] - sum(arm["shoulder"][2] for arm in arms) / 2), 1),
                wrists=[[round(100 * (w - e), 1) for w, e in zip(arm["wrist"], eyes)] for arm in arms])


def trial(stage):
    """The shoulders go down under the eyes by the 4 and 8 cm of the menu, and the hands stay at the controllers. Four looks at each height, to compare by eye. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    kept, center, rows = stage.ask("panel")["fit"][KEY], stage.neutral_height(), {}
    stage.note(shoulders=rows)
    try:
        for lower in (0, 4, 8):
            stage.expect(stage.ask("panel", "set", KEY, str(lower)).get("ok") is True, "the setting is taken")
            for name, yaw, pitch in LOOKS:
                stage.head(yaw=yaw, pitch=pitch, y=center)
                stage.hands(left=(-.2, center - .25, -.38, 0, 45, 0), right=(.2, center - .25, -.38, 0, 45, 0))
                stage.pause(.8)
                if name == "ahead":
                    rows[lower] = measured(stage)
                stage.look(f"{name}-{lower}")
    finally:
        stage.ask("panel", "set", KEY, str(kept))
        stage.head(y=center), stage.hands()
    for lower in (4, 8):
        down = rows[lower]["under"] - rows[0]["under"]
        stage.expect(abs(down - lower) < 1.5, f"{lower} cm in the menu are {down:.1f} on the body: {rows}")
        apart = max(math.dist(a, b) for a, b in zip(rows[0]["wrists"], rows[lower]["wrists"]))
        stage.expect(apart < 1.5, f"and the hands stay where they were, not {apart:.1f} cm away: {rows}")
