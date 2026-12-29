from cargo_flight import prepare
from grenade_trials import GrenadeWheel, launch_once


def trial(stage):
    """Observe one native controller launch of the offered grenade. Use a clear outdoor test scene."""
    if stage.context.get("scene") == "interior":
        stage.broken("use a clear outdoor scene for a native launch")
    wheel = GrenadeWheel(stage)
    prepare(stage)
    target = wheel.candidate()
    wheel.native()
    try:
        wheel.equip(target)
        stage.note(prelaunch_stock=wheel.catalog()["items"])
        launch_once(stage, wheel, target)
        stage.note(postlaunch_stock=wheel.catalog()["items"])
    finally:
        stage.sim("input clear")
        wheel.stow()
