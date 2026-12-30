SPREAD = {"left": (-.62, 1.45, 0, 0, 0, 0), "right": (.62, 1.45, 0, 0, 0, 0)}


def trial(stage):
    """Spread arms hold both straps on a walk before a warning, or at rest while off balance. Scene slope-2."""
    # No scene pulls the player over, so the mod is told how far he leans. The arms and the straps are real.
    def phase(name, lean=0, walk=0, pulls=None):
        stage.ask("set", "balance.lean", str(lean))
        stage.stick(0, walk)
        stage.pause(4 if walk else 1.5)
        balance, felt = stage.ask("balance"), stage.ask("vr", "status").get("balance")
        if not felt or not (balance.get("ok") and balance.get("first_person")):
            stage.unknown("need the balance of a player on foot in first person")
        stage.note(**{name: {"lean": balance["lean"], "felt": felt, "held": (held := [balance["left_held"], balance["right_held"]])}})
        if pulls is not None and (balance["unstable"] or felt["side"] != "none" or felt["pulls"] != pulls):
            stage.unknown("a real pull during the walk would also let reactive arms pass")
        return held, felt["arms_opened"], felt["pulls"]

    stage.weapon(False)
    try:
        _, before, at_rest = phase("rest")
        stage.hands(**SPREAD)
        held, walking, _ = phase("walk_spread", walk=.85, pulls=at_rest)
        stage.expect(held == [True, True] and walking == before + 1, "spread arms hold both straps on a walk before a warning")
        stage.hands()
        stage.expect(phase("falls", .8)[:2] == ([False, False], walking), "hands at rest hold no strap off balance")
        stage.hands(**SPREAD)
        held, opened, _ = phase("falls_spread", .8)
        stage.expect(held == [True, True] and opened == walking + 1, "spread arms hold both straps while he loses his balance")
        stage.hands()
        stage.expect(phase("arms_in", .8)[0] == [False, False], "arms that come in let go")
        stage.hands(**SPREAD)
        stage.expect(phase("again", .8)[0] == [True, True], "and hold again")
        stage.expect(phase("well")[0] == [True, True], "also once he stands well, while the arms are out")
        stage.hands()
        stage.expect(phase("well_arms_in")[0] == [False, False], "until they come in")
        stage.hands(**SPREAD)
        stage.expect(phase("well_spread")[0] == [False, False], "and arms spread by somebody who stands well hold no strap")
    finally:
        stage.ask("set", "balance.lean", "0")
        stage.sim("input clear")
        stage.hands()
