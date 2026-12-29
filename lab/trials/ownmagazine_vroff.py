from datetime import datetime

from ammo_weapon import AmmoWeapon
from own_magazine_trial import HANDS, vr_off_in_the_page


def trial(stage):
    """VR off, the D-pad and VR on inside the System page leave the game running, first with no reload and then with a magazine out. Scene slope-2."""
    if stage.context.get("scene") != "slope-2" or not stage.context.get("scene_sha256"):
        stage.broken("this trial requires the slope-2 save copy")
    timeline = []
    stage.note(timeline=timeline)  # the clock of the mod's log
    stage.context["restore_private_scene"] = True

    def at(step):
        timeline.append(f"{datetime.now():%H:%M:%S.%f} {step}")

    kept = stage.ask("panel")["fit"]["auto_reload"]
    try:
        stage.expect(stage.ask("panel", "set", "auto_reload", "0").get("ok") is True, "automatic reload off")
        for out in (False, True):
            if not stage.weapon(True):
                stage.unknown("the game drew no weapon")
            stage.hands(**HANDS)
            selection = AmmoWeapon(stage)
            for choice in selection.offered():
                stage.pause(.4)
                if choice["kind"] == "long" and stage.ask("gun", "magazine").get("available") is True:
                    vr_off_in_the_page(stage, selection, choice, at, out)
                    break
            else:
                stage.unknown("no offered long gun has a magazine of its own")
    finally:
        at("cleanup")
        stage.sim("input clear", "hand l valid on")
        stage.ask("panel", "set", "auto_reload", str(kept))
        if not stage.ask("menu").get("pages"):
            stage.weapon(False)
