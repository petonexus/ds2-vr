from room_trial import change_place


def trial(stage):
    """Choices in the player's room until the player stands outside it: how one leaves, and first person again out there. Scene private-room."""
    change_place(stage, most=12, leave=True)
