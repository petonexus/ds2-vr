from human_melee import Bout
from melee_evidence import own_blows
from quick_punch import action, missing, series


@own_blows
def trial(stage):
    """Every punch of a quick series is a blow of the game, no blow comes without a fist, and the row ends by itself. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if action(stage) != 1 or stage.ask("gun").get("gun"):
        stage.broken("start on foot with empty hands")
    bout = Bout(stage)
    try:
        bout.person.act(1)
        rows = series(bout)
        for told in rows:
            stage.expect(told["blows"] <= told["thrown"], f"no blow without a fist ({told})")
            stage.expect(told["blows"] >= told["thrown"], f"each fist that counts has a blow of its own ({told})")
        stage.expect(any(told["again"] for told in rows), "a quick fist has the blow that is on begin afresh")
        if missing(rows):
            stage.unknown(f"the simulator did not give every punch of: {missing(rows)}")
    finally:
        stage.sim("input clear")
        stage.hands()
