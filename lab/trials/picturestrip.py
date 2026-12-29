"""The strip of the VR panel that compares the forms of the picture, used as he would: by hand."""
from picture_forms import by_hand


def trial(stage):
    """Open the panel, shrink it to the strip, change the form with the stick, mark the best with A and go back with B. Open any scene on foot, with DS2VR_OWN_FRAMES=1."""
    by_hand(stage)
