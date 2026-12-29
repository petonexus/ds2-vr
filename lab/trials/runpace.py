from human_run import Runner

KEY = "run_pace_percent"


def trial(stage):
    """The mod raises a run kept up by the arms as the menu says, and he gets on faster: at 0, at 60 and at 0 % again. Scene slope."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    kept, runner, rows = stage.ask("panel")["fit"][KEY], Runner(stage), []
    try:
        runner.rest("walk", 1, walk=(0, 1))
        for percent in (0, 60, 0):
            stage.expect(stage.ask("panel", "set", KEY, str(percent)).get("ok") is True, "the setting is taken")
            rows.append(runner.swing(f"run at {percent}", 2.8, walk=(0, 1)))  # the pace takes 1.2 s to come, and `mps` is of the last half second
            runner.rest(f"rest after {percent}", 1.3)
            runner.about()  # back over the same ground
    finally:
        stage.ask("panel", "set", KEY, str(kept))
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.hands()
    slow, fast, again = rows
    if min(row["mps"] for row in rows) < 1:
        stage.unknown(f"he does not run here: {rows}")
    stage.expect([row["pace"] for row in rows] == [100, 160, 100], f"the mod raises the run by what the menu says: {rows}")
    gain = 2 * fast["mps"] / (slow["mps"] + again["mps"])
    stage.note(gain=round(gain, 2))
    stage.expect(gain >= 1.4, f"and he gets on at least 40 % faster, not {gain:.2f} times as fast: {rows}")
