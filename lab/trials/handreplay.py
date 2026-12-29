from hand_replay import run


def trial(stage):
    """What a player's hands and head really did, played again from his motion log: his right glove goes as his hand went, in the arms and in the pictures.
    F5 of R40. DS2VR_TRIAL_REPLAY: the file of tools/motion_log.py --export, with `quick`; DS2VR_TRIAL_AT: seconds in it for pictures. DS2VR_OWN_FRAMES=1."""
    run(stage)
