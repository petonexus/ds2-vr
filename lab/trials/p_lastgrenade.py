from cargo_flight import prepare
from grenade_trials import GrenadeWheel
from hand_throw import swing, throw_all
from human_motion import Person


def trial(stage):
    """A grenade leaves as the hand opens. A second one thrown at once is still a grenade, and after the last the hand is empty and free. The wheel shows that one as empty and does not give it. Scene slope-2."""
    prepare(stage)
    wheel, person = GrenadeWheel(stage), Person(stage, 8)
    kept, target = stage.ask("panel")["fit"].get("immersive_grenades", 0), wheel.candidate()
    stage.ask("panel", "set", "immersive_grenades", "1")
    stage.ask("path", "start")

    def stock():
        item = wheel.item(wheel.catalog(), target)
        return sum((item.get("grenade_stock") or {}).values()) if item else 0
    held = stage.ask("arms").get("held") or {}
    if held.get("cargo_left") or held.get("cargo_right"):
        stage.broken("start without cargo in the hands")
    try:
        try:
            wheel.equip(target)
        finally:
            stage.note(drawn=[wheel.held(), stock(), stage.ask("arms").get("empty_grenade_looks")])
        person.act(.6, r=swing(0))
        person.act(.6, fist_r=(1, .1))
        rows = throw_all(stage, wheel, person, stock)
        stage.look("after-the-last")
        flown = [row for row in rows if row["flew"]]  # a stall of 75 ms in the bench breaks a stroke off
        stage.expect(len(flown) >= 2 and not stock(), f"grenades were thrown down to the last: {rows}")
        gone = stage.until("the empty hand put down", lambda: not wheel.held().get("state"), 5)
        stage.note(states=wheel.native()["states"], free=gone, right=stage.ask("arms")["held"]["right"], empty_looks=stage.ask("arms").get("empty_grenade_looks"))
        stage.expect(all(row["flew"] == 1 and 0 <= row["after_ms"] <= 200 for row in flown), f"each leaves as the hand opens: {flown}")
        stage.expect(all(row["apart"] is not None and row["apart"] < .01 for row in flown), f"and starts where the hand was: {flown}")
        person.act(.3, fist_r=(0, 0))  # his hand is still closed for the next one, and a closed hand opens no wheel
        stage.hands()
        wheel.refuses(target)
    finally:
        stage.sim("input clear")
        stage.ask("panel", "set", "immersive_grenades", str(int(kept)))
        stage.ask("path", "stop")
        wheel.stow()
