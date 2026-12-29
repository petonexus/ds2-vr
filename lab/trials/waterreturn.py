from post_trial import walk_to_field
from water_trial import approach_water, back_to_shore


def trial(stage):
    """Wade from field-04, verify feedback on the way in and check water cues stop after returning to dry ground."""
    try:
        walk_to_field(stage, 122)
        # A backward step is much shorter than a forward one at the same stick travel.
        approach_water(stage, wet_limit=18)
        back_to_shore(stage)
    finally:
        stage.head()
