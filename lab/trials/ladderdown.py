from ladder_trial import EYES, View, catch_ladder, kept_eyes, move, spot, take
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS

LOW, HIGH = EYES - .55, EYES - .25  # where a push up and a pull down begin


def trial(stage):
    """Hand over hand down a ladder of its own and up again, with the fingers round the rungs. In a private copy of slope-2."""
    rows, found = [], {}
    stage.note(ladder_down=rows, ladder=found)

    def climb(stage, trial):
        view, last = View(stage), None
        catch_ladder(stage, trial, found, watch=view.watch)
        view.watch(2)
        kept_eyes(stage, found)
        stage.head(y=EYES)
        stage.pause(.6)
        found["spot"] = spot(stage)
        height = lambda: trial.proof("climb")["body_position"][2]
        for name, way, sides in (("down", -1, "lrlrlr"), ("up", 1, "lr")):
            before = height()
            for side in sides:
                at = take(stage, side, HIGH if way > 0 else LOW)
                move(stage, side, at, way * .28, .5)
                last and stage.sim(f"grip {last} 0")
                last = side
            stage.pause(1.2)
            rows.append(dict(name=name, rose=round(height() - before, 2), hand=stage.ask("arms", "ladder").get("left" if last == "l" else "right")))
        take(stage, "l", EYES - .20), take(stage, "r", EYES - .42)
        for name, pitch in (("on-the-rungs", -20), ("looking-down", -60)):
            stage.head(y=EYES, pitch=pitch), stage.pause(.4)
            stage.picture(name, full=True)
        held = stage.ask("arms", "ladder")
        stage.expect(rows[0]["rose"] < -.9, f"six pushes go down: {rows}")
        stage.expect(rows[1]["rose"] > .25, f"two pulls go up: {rows}")
        missed = [(held.get(side) or {}).get("missed_m", 1) for side in ("left", "right")]
        stage.expect(max(missed) < .01 and held.get("stands") == 1, f"both gloves are on their rungs, from the end that is down: {held}")
        stage.expect(trial.exit_climb().get("action") == 1, "back on foot")
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=climb)
    finally:
        stage.neutral()
