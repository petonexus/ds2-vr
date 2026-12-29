from post_trial import approach_post, build_post
from terminal_trial import visits


def trial(stage):
    """Visit the access prompt near the new post twice without selecting an order or a materials action."""
    try:
        approach_post(stage, build_post(stage), building=False)
        visits(stage, building=False)
    finally:
        stage.head()
