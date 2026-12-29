def trial(stage):
    """What shakes the gamepad shakes the hands as much, never a lost one, and nothing goes on in a menu or after VR."""
    def told():
        state = stage.state()  # what the runtime was told, for the left and for the right controller
        if "hapticL" not in state:
            stage.broken("the simulator of this opening does not say how the controllers vibrate: open the game again")
        return state["hapticL"], state["hapticR"]
    def menu(state):  # as `menu` and `menus` do it: the menu moves for a while, and a press meanwhile is lost
        stage.game_menu() if state == "screen" else stage.press("menu")
        stage.until(f"the {state} after the menu button", lambda: stage.ask("vr", "status")["state"] == state, 15)
        stage.pause(1.5 if state == "screen" else 0.5)
    def shake():  # a menu shakes both sides while it opens, for almost two seconds: how strong it should feel, the pulses, the strongest
        before = told()
        stage.sim("haptics clear")
        stage.ask("rumble")
        menu("screen")
        stage.pause(1.5)
        asked, after = stage.ask("rumble"), told()
        if not asked.get("left") or not asked.get("right"):
            stage.unknown(f"the menu did not shake both sides of the gamepad ({asked})")
        stage.pause(1)
        stage.expect(after == told() and not after[0]["on"] and not after[1]["on"], "nothing goes on vibrating in the open menu")
        menu(stage.ready)
        return [(asked[side], now["applied"] - old["applied"], now["peak"]) for side, old, now in zip(("left_felt", "right_felt"), before, after)]
    stage.ask("rumble")
    stage.stick(0, 1)
    stage.pause(3)
    stage.stick(0, 0)
    stage.note(steps=stage.ask("rumble"))  # how much they shake depends on the ground, so nothing is expected of them
    for side, (felt, pulses, peak) in zip(("left", "right"), shake()):
        stage.expect(pulses and abs(peak - felt) < 0.06, f"the {side} hand got {pulses} pulses up to {peak:.3f}, for {felt:.3f}")
    stage.hands(left=None)
    (_, lost, _), (_, pulses, _) = shake()
    stage.expect(not lost and pulses, f"a lost left hand gets {lost} pulses, and the right one goes on with {pulses}")
    stage.hands()
    stage.game_menu()
    stage.until("both hands to vibrate", lambda: all(hand["on"] for hand in told()), 5)
    stage.ask("vr", "off", patience=30)
    stage.pause(1)
    stage.expect(not any(hand["on"] for hand in told()), "nothing vibrates after VR")
    stage.ask("vr", "on")  # the menu is still open: close it, and leave the game as the trial found it
    stage.until("the open menu on a screen", lambda: stage.ask("vr", "status")["state"] == "screen", 30)
    stage.pause(1)  # for the controllers to reach the game again
    menu(stage.ready)
