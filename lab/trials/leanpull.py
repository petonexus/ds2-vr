def trial(stage):
    """The hand of the side that pulls shakes, more near the fall, and the light shows that side; a walk shakes nothing. Scene slope-2."""
    # No scene pulls the player over, so the mod is told how far he leans. The shaking and the light are real.
    def phase(name, lean=0, walk=0):
        stage.ask("set", "balance.lean", str(lean))
        stage.stick(0, walk)
        stage.pause(.6)
        stage.sim("haptics clear")
        stage.pause(4 if walk else 1)
        state, balance, felt = stage.state(), stage.ask("balance"), stage.ask("vr", "status").get("balance")
        if "hapticL" not in state or not felt or not (balance.get("ok") and balance.get("first_person")):
            stage.unknown("need the vibration of both controllers and the balance of a player on foot in first person")
        seen = {"peak": [state["hapticL"]["peak"], state["hapticR"]["peak"]], "lean": balance["lean"], "felt": felt,
                "straps": [balance["left_held"], balance["right_held"]]}
        stage.note(**{name: seen})
        return seen

    stage.weapon(False)
    kept = stage.ask("panel")["fit"]["lean_light"]
    try:
        stage.ask("panel", "set", "lean_light", "1")
        for side, sign, own in (("right", 1, 1), ("left", -1, 0)):
            weak, strong = phase(f"{side}_weak", .55 * sign), phase(f"{side}_strong", .95 * sign)
            stage.look(f"light-{side}")
            stage.expect(strong["felt"]["side"] == side, f"the pull is to the {side}")
            stage.expect(strong["peak"][own] > weak["peak"][own] + .2 and weak["peak"][own] > .1, f"the {side} hand shakes, and more near the fall")
            stage.expect(not weak["peak"][1 - own] and not strong["peak"][1 - own], f"a pull to the {side} leaves the other hand still")
            stage.expect(strong["straps"] == [False, False], "it holds no strap for him")
        after = phase("well")
        # The game itself shakes the right hand by .144 now and then as he stands, also before any pull (run S001, 008).
        # The weak pull gives .3.
        stage.expect(after["felt"]["side"] == "none" and max(after["peak"]) < .2, "and it ends when he stands well")
        walk = phase("walk", walk=.85)["felt"]  # last: it leads to open snow, where a picture has nothing near to judge its depth by
        stage.expect(walk["pulls"] == after["felt"]["pulls"] and walk["side"] == "none", "a walk pulls to no side")
    finally:
        stage.ask("set", "balance.lean", "0")
        stage.ask("panel", "set", "lean_light", str(kept))
        stage.sim("input clear")
