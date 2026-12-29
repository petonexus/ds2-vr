STRIKE, KEY = {24, 25, 26, 114}, "punch_on_b"  # action flags: COMBO_ATTACKING, COMBO_ATTACK_STATE, COMBO_STATE, ATTACKING_BY_MELEE


def flags(stage):
    """The numbers of the action flags that are up; the trial is broken when the game says nothing of the hands."""
    words = (stage.ask("arms").get("held") or {}).get("flags", "").split()
    if not words:
        stage.broken("not on foot: the game says nothing about the hands")
    return {n for n in range(32 * len(words)) if int(words[n // 32], 16) >> n % 32 & 1}


def trial(stage):
    """Right B strikes nobody while "Punch on B too" is off, and with it on it starts a strike in first person, three taps out of three each. Bare hands, scene slope."""
    stage.until("the head taken", lambda: stage.ask("vr", "status")["first_person"], 15)
    stage.pause(1)  # the view blends back first, and a button held meanwhile presses nothing
    now, chosen = flags(stage), stage.ask("panel")["fit"][KEY]
    if 2 not in now or now & STRIKE or stage.ask("gun")["gun"]:
        stage.broken(f"not looking around in first person, bare-handed, with no strike going: {sorted(now & (STRIKE | {2}))}")
    struck = []
    try:
        stage.ask("panel", "set", KEY, "0")
        for _ in range(3):
            stage.sim("btn b press 150")  # the game's Melee: a press let go within 0.2 s strikes on the press
            for _ in range(15):
                stage.expect(not flags(stage) & STRIKE, "no strike after a tap of the right B while only the gesture is to strike")
                stage.pause(.1)
        stage.ask("panel", "set", KEY, "1")
        for _ in range(3):
            stage.sim("btn b press 150")
            struck.append(sorted(stage.until("a strike after a tap of the right B", lambda: flags(stage) & STRIKE, 3)))
            stage.pause(1.5)  # past the window for a next blow, so the next tap starts a strike of its own
            stage.until("the strike over", lambda: not flags(stage) & STRIKE, 5)
    finally:
        stage.ask("panel", "set", KEY, str(chosen))
    stage.note(struck=struck)
    stage.look("end")
