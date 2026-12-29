from melee_evidence import evidence, own_blows, require_move

STRIKE = {24, 25, 26, 114}  # the same melee flags checked by strike
START = dict(left=(-0.24, 1.34, -0.22, 0, 0, 0), right=(0.22, 1.43, -0.16, 0, 0, 0))


@own_blows
def trial(stage):
    """A closed hand at chest level goes forward and strikes with no button, with the index open and then closed too. Scene slope-2."""
    def flags(starting=False):
        held = stage.ask("arms").get("held") or {}
        words = held.get("flags", "").split()
        if len(words) < 4 or (starting and held.get("action") != 1):
            stage.broken(f"expected hand state on foot, got action {held.get('action')}")
        return {i for i in STRIKE if int(words[i // 32], 16) >> i % 32 & 1}

    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    try:
        for fist in (False, True):
            stage.hands(**START)
            stage.pause(1)
            if flags(starting=True) or stage.ask("gun").get("gun"):
                stage.broken("start with empty hands and no strike in progress")
            before = evidence(stage)
            stage.sim("grip r 1", *(("trigger r 1", "trigger l 1") if fist else ()))  # a fist closes the index too
            stage.pause(0.3)
            stage.expect(not flags(), "no attack at rest")
            start = stage.clock()
            for i in range(1, 6):
                stage.sim(f"hand r grip pose 0.22 1.43 {-0.16 - 0.08 * i:.3f} 0 0 0")
            elapsed = stage.clock() - start
            stage.note(**{f"duration_ms_{int(fist)}": round(1000 * elapsed)})
            if elapsed > 0.30:
                stage.unknown(f"the simulator took {elapsed:.2f} s to move 40 cm")
            strike = stage.until("a melee action from a forward swing", flags, 2)
            stage.note(**{f"struck_{int(fist)}": sorted(strike)})
            require_move(stage, before, "combo", "ordinary native melee")
            stage.pause(1.5)
            stage.until("the strike over with the grip still down", lambda: not flags(), 4)
            stage.sim("input clear")
    finally:
        stage.sim("input clear")
        stage.hands()
    stage.look("end")
