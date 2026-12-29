from datetime import datetime

from ammo_weapon import AmmoWeapon
from own_magazine_trial import HANDS, interrupt


def trial(stage):
    """A lost hand, another gun, the holster and the menu in the middle of a reload by hand: no round is lost and the gun still works. Scene slope-2."""
    if stage.context.get("scene") != "slope-2" or not stage.context.get("scene_sha256"):
        stage.broken("this trial requires the slope-2 save copy")
    selection, timeline = AmmoWeapon(stage), []
    stage.note(timeline=timeline)  # the clock of the mod's log

    def at(step):
        timeline.append(f"{datetime.now():%H:%M:%S.%f} {step}")

    kept = stage.ask("panel")["fit"]["auto_reload"]
    try:
        stage.expect(stage.ask("panel", "set", "auto_reload", "0").get("ok") is True, "automatic reload off")
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(**HANDS)
        for choice in selection.offered():
            stage.pause(.4)
            if choice["kind"] == "long" and stage.ask("gun", "magazine").get("available") is True:
                interrupt(stage, selection, choice, at)
                break
        else:
            stage.unknown("no offered long gun has a magazine of its own")
    finally:
        at("cleanup")
        stage.sim("input clear", "hand l valid on")
        menu = bool(stage.ask("menu").get("pages"))  # nothing is pressed into a menu that stayed open
        try:
            if menu:
                stage.context["restore_private_scene"] = True
            else:
                selection.restore()
        finally:
            stage.ask("panel", "set", "auto_reload", str(kept))
            stage.sim("input clear")
            if not menu:
                stage.weapon(False)
