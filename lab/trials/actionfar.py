from action_trial import LOOK_FAR, Actions

PEAKS = (("peaks", 0, -10), ("aside", -6, -10))  # in slope-2 they stand a little below the middle of the view


def trial(stage):
    """Look far in the wheel's Actions leaves one round picture that shows the middle of the view four times as large, goes along with a turning head, and shuts by X. Scene slope-2, best with DS2VR_OWN_FRAMES=1."""
    it = Actions(stage)
    try:
        plain = {}
        for name, yaw, pitch in PEAKS:
            stage.head(yaw=yaw, pitch=pitch)
            stage.pause(1)
            plain[name] = it.take(f"{name}-plain")
        it.choose(LOOK_FAR)
        for name, yaw, pitch in PEAKS:
            stage.head(yaw=yaw, pitch=pitch)
            it.shows_far(f"{name}-round")
            it.enlarges(name, plain[name])
        it.turns("turn", plain["peaks"], PEAKS[0][2])
        stage.head()
        stage.press("x", 150)
        it.is_shut("far")
        stage.expect(not it.wheel.held() and not it.wheel.page(), "and X did nothing else")
        stage.look("shut")
    finally:
        it.rest()
