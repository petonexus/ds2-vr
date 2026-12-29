EAR = (0.14, 1.66, 0.07, 0, 70, 0)  # the right grip beside the right ear of the head at 1.7 m: its stick is the D-pad


def state(stage):
    """How the game has the gun: None away, or the attack plugin's state: 2 in hand, 4 aimed, 8 reloading."""
    return (stage.ask("gun").get("gun") or {}).get("state")


def press(stage):
    """The D-pad right: the right stick pushed right while the right hand is at the right ear, let go and the hand back at rest."""
    stage.hands(right=EAR)
    stage.pause(0.3)
    stage.stick(1, 0, "r")
    stage.pause(0.3)
    stage.stick(0, 0, "r")
    stage.pause(0.15)
    stage.hands()
    stage.pause(0.15)


def trial(stage):
    """With VR on, a tap of the D-pad right draws the gun from the back and puts it away again, in first person."""
    try:
        if not stage.ask("gun").get("ready"):
            stage.unknown("the mod does not read the game's weapon")
        if state(stage) is not None:  # left out by the trial before: put it away, and see whether that works too
            press(stage)
            stage.until("the gun put away before the draw", lambda: state(stage) is None, 5)
        press(stage)
        stage.until("the D-pad right to draw the gun", lambda: state(stage) in (2, 4), 5)
        stage.note(drawn=state(stage))
        press(stage)
        stage.until("the D-pad right to put the gun away", lambda: state(stage) in (None, 0), 5)
        stage.note(away=state(stage))
    finally:
        try:
            stage.sim("input clear")
            stage.stick(0, 0, "r")
            stage.hands()
        finally:
            if state(stage) not in (None, 0):  # the trial leaves the gun as it found it: away
                press(stage)
                stage.pause(2)
            stage.note(left=state(stage))
