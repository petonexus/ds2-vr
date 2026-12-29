from ammo_weapon import AmmoWeapon
from own_magazine_trial import HANDS, prove


def trial(stage):
    """With automatic reload off, reload each offered gun of the slope-2 copy by hand: by B, then by running dry."""
    if stage.context.get("scene") != "slope-2" or not stage.context.get("scene_sha256"):
        stage.broken("this trial requires the slope-2 save copy")
    selection, offered = AmmoWeapon(stage), []
    stage.note(offered=offered)
    kept = stage.ask("panel")["fit"]["auto_reload"]
    try:
        stage.expect(stage.ask("panel", "set", "auto_reload", "0").get("ok") is True, "automatic reload off")
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(**HANDS)
        failures, strays = [], []
        for choice in selection.offered():
            stage.pause(.4)
            magazine = stage.ask("gun", "magazine")
            offered.append({"choice": choice, "magazine": magazine})
            if choice["kind"] not in ("long", "pistol") and magazine.get("available") is not False:
                strays.append(f"{choice['model']}: a {choice['kind']} says that it has a magazine of its own")
            if choice["kind"] not in ("long", "pistol") or magazine.get("available") is not True:
                continue
            failures.append(prove(stage, choice["model"], choice["kind"]))
            stage.until("the same gun ready again", lambda: selection.current() is not None, 5)
        if not failures:
            stage.unknown("no offered gun reloads by hand")
        wrong = [*filter(None, failures), *strays]
        stage.expect(not wrong, "; ".join(wrong) or "each gun reloads by hand, and nothing else does")
    finally:
        try:
            stage.head()
            stage.sim("input clear")
            selection.restore()
        finally:
            stage.ask("panel", "set", "auto_reload", str(kept))
            stage.sim("input clear")
            stage.weapon(False)
