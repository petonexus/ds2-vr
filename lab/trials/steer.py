def trial(stage):
    """The truck takes the hand wheel, the coffin board only the stick. Scene vehicle or open-ground."""
    board = stage.context.get("scene") == "open-ground"
    def pose(tilt):
        stage.hands(left=(-0.20, 1.34 + tilt, -0.40, 0, 0, 0), right=(0.20, 1.34 - tilt, -0.40, 0, 0, 0))
        before = stage.ask("pad", "status").get("polls", 0)
        stage.pause(0.45)
        pad = stage.ask("pad", "status")
        if not (pad.get("connected") and pad.get("xr") and pad.get("fresh") and pad.get("polls", 0) > before):
            stage.unknown("no new poll of a connected controller with fresh XR input")
        return [pad[k] for k in ("lx", "ly", "lt", "rt")]

    try:
        pose(0)
        held = stage.ask("arms").get("held") or {}
        if held.get("action") != 14:
            stage.broken("start in a parked vehicle")
        stage.expect(held.get("board") is board, "the camera and driver identify the vehicle in this scene")
        stage.sim("grip l 1", "grip r 1")
        neutral = pose(0)
        stage.expect(not any(neutral), "grasping the wheel must not steer or press a pedal")
        right, left = pose(0.12), pose(-0.12)
        stage.note(neutral=neutral, right=right, left=left)
        if board:
            stage.expect(not any(right + left), "hand tilt cannot steer the board or press either trigger")
        else:
            stage.expect(right[0] > 25000 and left[0] < -25000 and not any(right[1:] + left[1:]), "both directions with no pedals")
        stage.stick(0.55, 0)
        stick = pose(-0.12)
        stage.stick(0, 0)
        stage.sim("grip l 0")
        free = pose(0.12)
        override = abs(stick[0] - 18022) <= 1 if board else stick[0] > 12000
        stage.expect(override and not any(stick[1:] + free),
                     "55% stays 55% on the board and overrides the wheel, without pedals or residual steering")
        stage.sim("trigger l 0.47")
        brake = pose(0)
        stage.note(stick=stick, free=free, brake=brake)
        stage.expect(90 < brake[2] < 150 and not any(brake[:2]) and not brake[3],
                     "the left trigger brakes without steering or accelerating")
        stage.expect((stage.ask("arms").get("held") or {}).get("action") == 14, "stay in the vehicle")
    finally:
        stage.sim("grip l 0", "grip r 0", "trigger l 0", "stick l 0 0")
        stage.hands()
