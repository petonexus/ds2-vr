from body_fit_trial import BodyFit


def trial(stage):
    """Measure a parked or standing head, arms, height adjustment and recentering."""
    fit = BodyFit(stage)
    height = stage.neutral_height()
    stage.ask("path", "start")
    try:
        fit.run(height)
    finally:
        stage.sim("input clear")
        stage.ask("panel", "close")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
