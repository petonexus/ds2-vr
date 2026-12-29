from human_wrist import Wrist


def trial(stage):
    """The wrist read like a watch shows upright gauges the size of a hand in both eyes; stick up opens weapons, down opens tools. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if stage.ask("gun").get("gun"):
        stage.broken("start with empty hands")
    wrist = Wrist(stage)
    stage.ask("path", "start")
    try:
        wrist.person.act(1)
        for name, slant in (("wrist-level", 0), ("wrist-raised", 18), ("wrist-again", -8)):
            wrist.read(name, slant)
        wrist.glance("wrist-glance")
        wrist.push(1, "weapons")
        wrist.push(-1, "tools")
        wrist.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
