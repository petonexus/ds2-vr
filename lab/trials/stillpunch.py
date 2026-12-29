from human_melee import Bout
from quick_punch import action
from still_punch import OWN, PUNCHES, punches, still


def trial(stage):
    """Twenty punches into the air leave his body and the game's camera where they are, and each has its blow. Scene slope-2.
    A few with the game's own blow come after them: if those move nothing either, the still body says nothing. Nobody is there to be hit."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if action(stage) != 1 or stage.ask("gun").get("gun"):
        stage.broken("start on foot with empty hands")
    lent, bout, rows = lambda: stage.ask("fists", "status")["all"].get("lent", 0), Bout(stage), []
    stage.ask("path", "start")
    try:
        bout.person.act(1)
        before = lent()
        told = punches(bout, rows, "lent", PUNCHES)
        had = lent() - before
        stage.ask("set", "punch.lend", "0")
        own = punches(bout, rows, "the game's own", OWN)
        stage.note(lent=had)
        stage.expect(had == sum(one["thrown"] for one in told), f"each of them has a lent blow: {had} of {len(told)}")
        for one in told:
            stage.expect(one["blows"] == one["thrown"], f"one blow for each fist ({one})")
            stage.expect(still(one), f"body and camera stay where they are ({one})")
        if all(map(still, own)):
            stage.unknown(f"the game's own blow moved nothing here either: {own}")
    finally:
        stage.ask("set", "punch.lend", "2")  # as every opening starts
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.hands()
