from human_melee import Bout
from quick_punch import action, row, series


def trial(stage):
    """Every punch has a blow that the game did not begin, one for each fist, and with none lent the game's own come as before. Scene slope-2.
    Run it FRESH: three of his five lost punches of 25 December came before the game's own first blow, and only a new game says what those get."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if action(stage) != 1 or stage.ask("gun").get("gun"):
        stage.broken("start on foot with empty hands")
    lent = lambda: stage.ask("fists", "status")["all"].get("lent", 0)
    bout, own = Bout(stage), []
    try:
        bout.person.act(1)
        fresh, before = not stage.ask("fists")["blows"], lent()
        row(bout, own, "the first", (0, .56), "r")
        stage.note(fresh=fresh, first_lent=lent() - before)
        if not own[0]["thrown"]:
            stage.unknown(f"the simulator gave no first punch: {own}")
        stage.expect(lent() - before == own[0]["thrown"], f"the first punches of an opening have one too: {lent() - before} lent, {own[0]}")
        before = lent()
        rows = series(bout)
        had, thrown = lent() - before, sum(told["thrown"] for told in rows)
        stage.note(lent=had, of=thrown)
        if not thrown:
            stage.unknown(f"the simulator gave no punch: {rows}")
        for told in rows:
            stage.expect(told["blows"] == told["thrown"], f"one blow for each fist that counts, and none without one ({told})")
        stage.expect(had == thrown, f"each of them lent: {had} of {thrown}")
        stage.ask("set", "punch.lend", "0")
        before = lent()
        row(bout, own, "the game's own", (0, .56), "r")
        stage.expect(own[-1]["blows"] == own[-1]["thrown"] and lent() == before, f"after it the game begins the blows itself again: {own}")
        if not fresh:
            stage.unknown("the game had begun blows before this trial, so nothing is said about the first of an opening: run it FRESH")
    finally:
        stage.ask("set", "punch.lend", "2")  # as every opening starts
        stage.sim("input clear")
        stage.hands()
