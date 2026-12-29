COUNTS = "copied", "skipped", "drawn", "late", "pulled", "work_us"
SECONDS = 8


def over(stage):
    """The headset's pairs a second while the head turns at 40 degrees a second, and what the recording's window did meanwhile."""
    stage.sim(f"head orbit 40 {1000 * SECONDS + 3000}")
    stage.pause(1)
    first, began = stage.ask("vr", "status"), stage.clock()
    stage.pause(SECONDS)
    last, took = stage.ask("vr", "status"), stage.clock() - began
    return (last["pairs"] - first["pairs"]) / took, {key: last["recording"][key] - first["recording"][key] for key in COUNTS}, took


def trial(stage):
    """The steady window for a recorder draws every picture of the headset, takes no pairs from it and goes when nobody records."""
    def window(there):
        stage.ask("set", "record.window", str(int(there)))
        stage.until(f"the window to be {'there' if there else 'gone'}", lambda: stage.ask("vr", "status")["recording"]["open"] == there, 6)
    if stage.ask("vr", "status")["recording"]["open"]:
        stage.broken("OBS is running, and the window goes only with it")
    before, idle, _ = over(stage)
    window(True)
    during, did, took = over(stage)
    window(False)
    after, _, _ = over(stage)
    stage.head()
    stage.note(pairs_per_second={"before": round(before, 1), "with_the_window": round(during, 1), "after": round(after, 1)},
               window={**did, "a_second": round(did["drawn"] / took, 1), "ms_a_picture": round(did["work_us"] / 1000 / max(1, did["drawn"]), 2)})
    stage.expect(not idle["copied"] and not idle["drawn"], "nothing is copied while nobody records")
    stage.expect(did["copied"] > 0.9 * during * took and did["skipped"] < 0.02 * did["copied"], f"it takes the headset's pictures: {did}")
    stage.expect(did["drawn"] / took > 45 and did["late"] < 0.05 * did["drawn"], f"it goes on evenly: {did['drawn'] / took:.0f} a second")
    stage.expect(during > 0.95 * min(before, after), f"{during:.1f} pairs a second with it, {before:.1f} before and {after:.1f} after")
