"""Rows of pictures without and with the way of the head (`own.place`), of what no picture at rest can judge."""
import head_way


def trial(stage):
    """Pictures in a row of a sway, a moving hand, a walk, a step aside and a turn are kept without and with the way of the head, to be looked at. DS2VR_OWN_FRAMES=1."""
    failures = stage.ask("vr", "status").get("xr_failures", 0)
    shots = head_way.moves(stage)
    stage.expect(len(shots) == 10 and all(count == 32 for count in shots.values()), f"every row is whole: {shots}")
    stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failures, "no frame of the headset failed")
