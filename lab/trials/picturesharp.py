"""How sharp the picture is in several forms and drawn sizes: the same view at full size, two visits of each in turns."""
from picture_sharp import run


def trial(stage):
    """Keep the same view in each picture that DS2VR_TRIAL_FORMS names, twice in turns.
    Such as 4@80,4@100,2@80: form and percent drawn, 2@80+own.steps=0 with a switch of its own, 2@auto as large as the mod finds.
    DS2VR_TRIAL_PART=detail checks each active form, watches card memory and reverses the second visit.
    DS2VR_TRIAL_PART=floor takes two fixed settings in ABBA order, the default is 3@80,2@80.
    It records the same rate without judging it. DS2VR_TRIAL_PITCH sets the fixed look in degrees (-25 for floor).
    DS2VR_TRIAL_ALIVE=1: head and hands never rest. Use DS2VR_OWN_FRAMES=1."""
    run(stage)
