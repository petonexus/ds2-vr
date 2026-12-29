from human_runpunch import Passing
from melee_evidence import own_blows


@own_blows
def trial(stage):
    """A punch on a walk, on a click's run and on an arm run begins the row of blows, with the stick let go before B. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    held = stage.ask("arms").get("held") or {}
    if held.get("action") != 1 or stage.ask("gun").get("gun"):
        stage.broken(f"start on foot with empty hands: {held.get('action')}")
    passing = Passing(stage)
    try:
        for way in ("click", "arms", "walk"):
            passing.punch(way)
        passing.bout.look()
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.hands()
    passing.verdict()
