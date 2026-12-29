from human_melee import AHEAD, Crate


def trial(stage):
    """A crate in the hand hits whoever is in reach once per swing, nobody on a walk, and leaves the hand as it opens. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    crate = Crate(stage)
    if (stage.ask("arms").get("held") or {}).get("cargo_right"):
        stage.broken("start with an empty right hand")
    try:
        crate.person.act(1)
        crate.take()
        crate.count("swing 1", crate.blows, crate.swing)
        crate.count("swing 2, the other hand closed", crate.blows, lambda: crate.swing(other=.8))
        crate.count("swing 3, walking", crate.blows, lambda: crate.swing(walk=(0, AHEAD[1])))
        crate.carry("carried with still arms", lambda look: crate.person.act(2, walk=(0, .8), watch=look))
        crate.person.act(.4, walk=(0, 0))
        crate.carry("carried on a walk", lambda look: crate.person.swing_arms(2, fist=crate.HELD, watch=look))
        crate.drop()
        crate.look()
        crate.verdict(1)
        crate.verdict(0)
        crate.verdict_drop()
    finally:
        stage.sim("input clear")
        stage.hands()
