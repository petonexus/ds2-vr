from human_melee import AHEAD, Bout
from melee_evidence import own_blows


@own_blows
def trial(stage):
    """A person's punches strike once each, standing and walking, and what a person does with closed hands otherwise never does. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    held = stage.ask("arms").get("held") or {}
    if held.get("action") != 1 or stage.ask("gun").get("gun"):
        stage.broken(f"start on foot with empty hands: {held.get('action')}")
    bout = Bout(stage)
    try:
        bout.person.act(1)
        for n, side in enumerate("rlr", 1):
            bout.count(f"standing punch {n}", 1, lambda: bout.punch(side))
        for n, side in enumerate("rlr", 1):
            bout.count(f"walking punch {n}", 1, lambda: bout.punch(side, (0, AHEAD[n])))
        for what, aim in (("at the belly", (.05, 1.18)), ("across to the other side", (-.14, 1.36)), ("out to its own side", (.36, 1.36))):
            for side in "rl":
                bout.count(f"punch {what}, {side}", 1, lambda: bout.punch(side, aim=aim))
        bout.count("loose arms walking", 0, lambda: bout.person.swing_arms(2.2))
        bout.count("fists walking", 0, lambda: bout.person.swing_arms(2.2, (0, -.8), fist=(.9, .6)))
        bout.count("running with bent elbows", 0, lambda: bout.person.swing_arms(2.2, rate=1.3, reach=.19, fist=(.9, .6), lift=.22))
        for what in (bout.straps, bout.reach_down, bout.reach_back, bout.fix_headset):
            bout.count(what.__name__.replace("_", " "), 0, what)
        bout.look()
        bout.verdict(1)
        bout.verdict(0)
    finally:
        stage.sim("input clear")
        stage.hands()
