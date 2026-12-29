from wheel_trial import Pointing


def trial(stage):
    """The right stick lights an item of the wheel and the right grip takes it, without Y. Scene slope-2, on foot with empty hands."""
    wheel = Pointing(stage)
    if wheel.held():
        stage.broken("start on foot with empty hands")
    models = wheel.open()["models"]
    wheel.leave()
    single = [i for i, model in enumerate(models) if model and models.count(model) == 1]
    if not single:
        stage.unknown(f"no item of the wheel can be told from the others: {models}")
    wheel.grips(single[-1])  # the first one is where the push that opens the wheel leads
    wheel.stow()
