def trial(stage):
    """Pull each shoulder strap separately, release it, and check the physical trigger again. Scene slope-2."""
    def read(phase, side=None, seconds=.38):
        before = stage.ask("pad", "status").get("polls", 0)
        stage.pause(seconds)
        pad = stage.ask("pad", "status")
        balance = stage.ask("balance")
        if not (pad.get("connected") and pad.get("xr") and pad.get("fresh") and pad.get("polls", 0) > before
                and balance.get("ok") and balance.get("first_person")):
            stage.unknown("need a current native controller poll and first-person strap flags")
        triggers = [pad["lt"], pad["rt"]]
        held = [balance[name + "_held"] for name in ("left", "right")]
        expected = [side == "l", side == "r"]
        stage.note(**{phase: {"triggers": triggers, "held": held}})
        stage.expect([value > 30 for value in triggers] == held == expected,
                     f"{phase} selects only the expected native strap or stays neutral")

    try:
        read("rest")
        for side, sign in (("l", -1), ("r", 1)):
            stage.hands(**{("left" if side == "l" else "right"): (sign * .22, 1.24, -.17, 0, 0, 0)})
            stage.pause(.2)
            stage.sim(f"grip {side} 1")
            read(f"{side}_closed", seconds=.16)
            for height in (1.19, 1.13):
                stage.sim(f"hand {side} grip pose {sign * .22} {height} -.17 0 0 0")
            read(f"{side}_pulled", side)
            stage.sim(f"grip {side} 0")
            read(f"{side}_released")
        stage.sim("trigger l .70")
        read("manual_left", "l")
        stage.sim("trigger l 0")
        read("manual_released")
    finally:
        stage.sim("input clear")
        stage.hands()
