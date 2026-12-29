import boomerang_trials as boomerang
from hand_throw import swing, throw
from human_motion import Person


def trial(stage):
    """With the live switch on, the boomerang leaves as the hand opens, the hand draws and stows nothing while it flies, and holds it again afterwards. Only after the trial boomerang has passed. Scene slope-2."""
    wheel, person, strokes = boomerang.BoomerangWheel(stage), Person(stage, 8), []
    stage.note(strokes=strokes)
    target, kept = wheel.candidate(), stage.ask("panel")["fit"].get("immersive_grenades", 0)
    stage.ask("panel", "set", "immersive_grenades", "1")
    boomerang.switched(stage, True)
    try:
        wheel.equip(target)
        person.act(.6, r=swing(0))
        person.act(.6, fist_r=(1, .1))
        for stroke in range(4):  # a stall in the bench breaks a stroke off, as in p_lastgrenade
            if stroke:
                person.act(.4, fist_r=(0, 0))
                person.act(.6, r=swing(0), fist_r=(1, .1))
            stage.until("the closed hand to aim it", lambda: person.act(.1) or wheel.ready(target, 4), 8)
            before = wheel.native()
            gap = throw(person)
            row = boomerang.follow(stage, wheel, before, person.act)
            strokes.append(boomerang.stroke(before, wheel.native(), gap))
            if row["created"]:
                break
        boomerang.verdict(stage, row)
        away = [look for look in row["seen"] if look["where"] == "away"]
        stage.expect(all(look["state"] != 4 for look in away), f"the closed hand aims nothing while it is away: {away}")
        stage.until("the hand that is still closed holds it again", lambda: person.act(.1) or wheel.ready(target, 4), 8)
        person.act(.4, fist_r=(0, 0))
        stage.until("and the open hand no longer aims it", lambda: wheel.ready(target, 2), 5)
    finally:
        stage.sim("input clear")
        stage.ask("panel", "set", "immersive_grenades", str(int(kept)))
        wheel.stow()
