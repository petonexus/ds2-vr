from post_trial import walk_to_field
from water_trial import compare_views, walk_in


def trial(stage):
    """Compare stereo water views with zero baseline and symmetric lenses on the same field-04 approach."""
    try:
        walk_to_field(stage, 122)
        rows = walk_in(stage, 16)
        if rows[-1]["condition"] != "water":
            stage.unknown("did not find the water edge on this approach")
        compare_views(stage)
    finally:
        stage.head()
