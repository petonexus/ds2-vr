import json

FLAGS = ("active", "unstable", "left_strap", "right_strap", "left_held", "right_held")


def trial(stage):
    """Reads the lean of the player's balance standing, walking, and with each trigger held, and writes the series down. Scene slope."""
    series, began = [], stage.clock()

    def part(name, seconds):
        leans, seen = [], set()
        for _ in range(round(seconds / 0.25)):
            stage.pause(0.25)
            now = stage.ask("balance")
            stage.expect(now.get("ok"), f"balance answers with the lean and the flags: {now}")
            series.append({"part": name, "t": round(stage.clock() - began, 2), **now})
            leans.append(now["lean"])
            seen |= {flag for flag in FLAGS if now[flag]}
        stage.note(**{name: {"min": min(leans), "max": max(leans), "mean": round(sum(leans) / len(leans), 3), "seen": sorted(seen)}})

    part("standing", 1)
    stage.stick(0, 0.85)  # the push that walks at full speed
    part("walking", 4)
    stage.sim("trigger l 1")
    part("left_trigger", 1.5)
    stage.sim("trigger l 0", "trigger r 1")
    part("right_trigger", 1.5)
    stage.sim("trigger r 0")
    stage.stick(0, 0)
    (stage.folder / "balance.json").write_text(json.dumps(series, indent=1), encoding="ascii")
    if not any(now["active"] for now in series):
        stage.unknown("the lean does not run here")
