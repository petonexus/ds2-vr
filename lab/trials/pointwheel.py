from wheel_trial import Pointing


def trial(stage, most=3):
    """The right hand points at items of the wheel and closes: that very item comes into the hand. Closed on no item it shuts the wheel, which opens in a walk too."""
    wheel = Pointing(stage)
    if wheel.held():
        stage.broken("start on foot with empty hands")
    page = wheel.open()
    models = page["models"]
    chosen = [i for i, model in enumerate(models) if model and models.count(model) == 1][-most:]  # the first one is where the stick rests
    if not chosen:
        stage.unknown(f"no item of the wheel can be told from the others: {models}")
    wheel.leave()
    for index in chosen:
        wheel.takes(f"item{index}", index, wheel.open())
        wheel.stow()
    wheel.dismisses()
    wheel.walks()
