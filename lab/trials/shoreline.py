from post_trial import walk_to_field
from water_trial import approach_water


def trial(stage):
    """Record stereo shore and surface views and measure water effort in the named field-04 copy."""
    try:
        walk_to_field(stage, 122)
        approach_water(stage)
    finally:
        stage.head()
