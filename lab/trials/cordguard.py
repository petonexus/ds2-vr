import gate_trial as gate


def trial(stage):
    """What the game's data says of a guard with the cord, held and pulled taut by the left grip, and with what comes before it in the hands. Scene slope."""
    guards = {}
    fields = stage.ask("type", "DSWeaponParameter").get("fields") or {}
    stage.note(guards=guards, fields={name: at for name, at in fields.items() if "guard" in name.lower()})
    gun = lambda: stage.ask("gun").get("gun") or {}
    if gun():
        stage.broken("start with empty hands")
    first = held = gate.y_tap(stage)
    try:
        for _ in range(12):
            if not held:
                stage.unknown("Y puts nothing into the hands")
            guards[f"{held['kind']} {held['id']}"] = stage.ask("gun", "guard")
            if held["kind"] == "cord":
                break
            held = gate.y_tap(stage, True)
        else:
            stage.unknown(f"no cord among what he carries: {list(guards)}")
        stage.sim("grip l 1")
        taut = gate.comes(stage, lambda: gun().get("state") == 4, 3)
        stage.pause(.5)
        guards["taut"] = stage.ask("gun", "guard")
        stage.picture("taut")
        stage.sim("grip l 0")
        stage.pause(.5)
        allowed = guards["taut"].get("allowed")
        stage.note(taut=bool(taut), answer={0: "no", 1: "yes"}.get(allowed, "not answered"))
        if not taut:
            stage.unknown("the left grip did not pull the cord taut")
        if allowed not in (0, 1):
            stage.unknown(f"the byte of the guard is neither 0 nor 1: {guards['taut']}")
    finally:
        stage.sim("input clear")
        for _ in range(12):  # back to what was used last, then empty hands
            if not gun() or gun().get("id") == first.get("id"):
                break
            gate.y_tap(stage, True)
        if gun() and gate.y_tap(stage):
            stage.broken("a last tap of Y did not put it away")
