def shot(stage):
    """One pull of the right trigger: the strongest each hand felt, and the strongest the game itself asked of its gamepad."""
    stage.pause(1)  # the kick before dies away
    stage.sim("haptics clear")
    stage.ask("rumble")  # its strongest starts again
    before = stage.ask("gun")["shots"]
    stage.sim("trigger r 1")
    for _ in range(30):
        if (now := stage.ask("gun"))["shots"] > before:
            break
        stage.pause(0.1)
    stage.sim("trigger r 0")
    stage.pause(0.3)
    if now["shots"] == before:
        stage.unknown(f"the gun sent no bullet for a pull ({now['gun']})")
    state, game = stage.state(), stage.ask("rumble")  # a simulator without vibration refused the clear above
    return {"left": state["hapticL"]["peak"], "right": state["hapticR"]["peak"], "game": max(game["left_felt"], game["right_felt"])}


def trial(stage):
    """Each shot of a gun drawn in the right hand kicks that hand, and the other one never as hard. Scene slope-2."""
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(right=(0.1, 1.4, -0.4, 0, 90, 0))  # the right grip, the gun in it pointing ahead
        scale = stage.ask("panel")["fit"]["vibration_percent"] / 100  # the personal fit scales every pulse, up to full
        kick = min(1, 0.9 * scale)
        stage.sim("trigger l 1")
        still = stage.ask("gun")["shots"]
        stage.pause(3)  # aiming alone sends no bullet, so it kicks nothing
        stage.expect(stage.ask("gun")["shots"] == still, "aiming for 3 s without a pull counts no shot")
        shots = [shot(stage) for _ in range(3)]
        stage.note(shots=shots)
        stage.look("shot")
        if any(min(1, s["game"] * scale) >= kick for s in shots):
            stage.unknown(f"the game's own vibration is as strong as the kick, which then cannot be told apart: {shots}")
        stage.expect(all(s["right"] >= kick - 0.01 for s in shots), f"each shot kicks the right hand at {kick:.2f} or more: {shots}")
        stage.expect(all(s["left"] < kick - 0.01 for s in shots), f"and never the left one as hard: {shots}")
    finally:
        try:
            stage.sim("input clear")
        finally:
            stage.weapon(False)