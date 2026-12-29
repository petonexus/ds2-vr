"""The launcher's check of the card: the scale goes there and back, and comes back too when the panel opens or the game is gone."""
from card_check_trial import run


def trial(stage):
    """Open with DS2VR_OWN_FRAMES=1 DS2VR_EYE_HEIGHT=2016, outdoors. About four and a half minutes; no pictures."""
    run(stage)
