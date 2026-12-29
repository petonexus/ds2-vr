from post_trial import approach_post, build_post
from terminal_trial import visits


def trial(stage):
    """Use one offered bridge kit in a named copy. Inspect and cancel only a native construction offer."""
    try:
        built = build_post(stage, bridge=True)
        approach_post(stage, built, bridge=True)
        visits(stage, building=True)
    finally:
        stage.head()
