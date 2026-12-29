from terminal_trial import visits


def trial(stage):
    """Approach the interior terminal or start at its prompt in a save copy. Open and cancel it twice."""
    if not stage.context.get("scene") or not stage.context.get("scene_sha256"):
        stage.unknown("use a named save copy beside a regular terminal")
    visits(stage, building=False)
