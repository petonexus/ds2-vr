import math
from statistics import median


def trial(stage):
    """Measure a sustained right-stick turn at 60 degrees per second: its rate at the camera, and how evenly the mod showed it."""
    key = "smooth_turn_dps"
    original = stage.ask("panel").get("fit", {}).get(key)
    if type(original) not in (float, int):
        stage.unknown("no readable smooth turn setting")
    rows, sums = [], []
    try:
        selected = stage.ask("panel", "set", key, "60")
        stage.expect(selected.get("fit", {}).get(key) == 60, "select 60 degrees per second")
        stage.head()
        stage.ask("path", "start")
        for side in (0, 1, 0):
            stage.stick(side, 0, side="r")
            stage.pause(.1 if side else .5)  # a turn is counted once it is over
            if not side:
                sums.append(stage.ask("vr", "status")["turn_steps"])
                cursor = stage.ask("path")["count"]
            for _ in range(6 * side):
                stage.pause(.35)
                batch = stage.ask("path", "marks", str(cursor))
                if not batch.get("ok") or len(batch.get("frames", ())) != len(batch.get("marks", ())):
                    stage.unknown("no matched turn frames and head leases")
                rows.extend((f[1], math.degrees(math.atan2(-f[14], f[15])), m[1]) for f, m in zip(batch["frames"], batch["marks"]))
                cursor = batch["frames"][-1][0] if batch["frames"] else cursor
    finally:
        stage.stick(0, 0, side="r")
        stage.ask("path", "stop")
        stage.ask("panel", "set", key, str(original))
    if len(rows) < 40 or sum(bool(row[2]) for row in rows) < len(rows) * .9:
        stage.unknown("too few frames tied to a tracked head during the stick turn")
    rates = [1000 * math.remainder(b[1] - a[1], 360) / (b[0] - a[0]) for a, b in zip(rows[7:-7], rows[8:-7]) if b[0] > a[0]]
    if len(rates) < 25 or not any(abs(rate) > 5 for rate in rates):
        stage.unknown("no measured smooth turn from the right stick")
    steps = {name: sums[1][name] - sums[0][name] for name in sums[1] if name not in ("refreshes", "delay_ms")}
    stage.note(turn_rates={"median_dps": median(rates), "low_dps": min(rates), "high_dps": max(rates), "samples": len(rates)}, turn_steps=steps)
    stage.expect(abs(median(rates) + 60) < 12, "the tracked view turns right near the selected rate")
    stage.expect(steps["pictures"] > 40 and steps["uneven"] < steps["pictures"] * .1, "the turn is shown by even steps")
    stage.look("after-stick-turn")
