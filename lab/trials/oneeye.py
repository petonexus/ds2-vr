"""One eye drawn by the game and the other made by the mod, against both drawn: the card's time for a pair, the pace, and pictures in a row."""
from one_eye_trial import run


def trial(stage):
    """Compare one eye with both. DS2VR_TRIAL_PART=steady measures One eye against Crisper middle without pictures at 90 Hz.
    Use slope-2 for a walk too, or open-ground on the parked board. DS2VR_TRIAL_VISITS=4 doubles the measured time.
    DS2VR_TRIAL_SCALE=80 to 100 applies to One eye only. The reference stays at 80.
    DS2VR_TRIAL_PART=fight goes from open-ground to a fight. DS2VR_TRIAL_FORM=2, 3 or 4 selects one form.
    DS2VR_TRIAL_GLOVE=1 records each hand's counters. If an effect appeared and a target is still in reach,
    the glove test runs after timing. Read glove_check separately from fight_check."""
    run(stage)
