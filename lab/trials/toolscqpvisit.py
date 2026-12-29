from post_trial import approach_post, build_post
from terminal_trial import visits


def trial(stage):
    """Approach the new post on the field-04 copy and open and cancel its construction terminal twice."""
    try:
        approach_post(stage, build_post(stage))
        visits(stage, building=True)
    finally:
        stage.head()
