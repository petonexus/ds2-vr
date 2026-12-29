from board_strip import run
from one_eye_share import switches


def trial(stage):
    """The board from full speed on, up to ten single refreshes in both eyes, each with its kind: a shadow that ends at a level line in a drawn one is a fault.
    In a made picture it is noted only (`lines` and `pictures`: how wide the line is, how many rows from below, and how fast he went).
    At least one drawn and two made ones have to come, or nothing is known. Each takes the simulator .6 s, and the next is asked for after that.
    Open open-ground with DS2VR_OWN_FRAMES=1, the same on the build in question and on the one before it, or with
    DS2VR_TRIAL_SET=own.ride=0, which is how it was until R41."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground, whose road is known")
    stage.note(switches=switches(stage))
    run(stage)
