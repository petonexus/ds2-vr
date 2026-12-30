from contextlib import ExitStack
from ammo_weapon import AmmoWeapon
from own_magazine_trial import HANDS, prove
from perf_measure import fit

def trial(stage):
    """Reload 158, 47 and every other offered gun with its own magazine in slope-2, by B and by running dry."""
    if stage.context.get("scene") != "slope-2" or not stage.context.get("scene_sha256"):
        stage.broken("this trial requires the slope-2 save copy")
    selection, offered, verified = AmmoWeapon(stage), [], []
    stage.note(offered=offered, verified_models=verified)
    kept, wrong = stage.ask("panel")["fit"], []
    with ExitStack() as cleanup:
        for key in ("auto_reload", "magazine_on_b", "physical_reload"):
            if kept[key]:
                cleanup.callback(fit, stage, key, kept[key])
                fit(stage, key, 0)
        cleanup.callback(stage.weapon, False)
        cleanup.callback(stage.sim, "input clear")
        cleanup.callback(selection.restore)
        cleanup.callback(stage.sim, "input clear")
        cleanup.callback(stage.head)
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(**HANDS)
        for choice in selection.offered():
            stage.pause(.4)
            magazine = stage.ask("gun", "magazine")
            offered.append({"choice": choice, "magazine": magazine})
            if choice["kind"] not in ("long", "pistol") and magazine.get("available") is not False:
                wrong.append(f"{choice['model']}: a {choice['kind']} says that it has a magazine of its own")
            if choice["kind"] not in ("long", "pistol") or magazine.get("available") is not True:
                continue
            model = choice["model"]
            stage.expect((stage.ask("gun").get("gun") or {}).get("id") == model, f"the drawn gun matches model {model}")
            failure = prove(stage, model, choice["kind"])
            stage.until("the same gun ready again", lambda: selection.current() == choice, 5)
            if failure:
                wrong.append(failure)
            else:
                verified.append(model)
        wrong.extend(f"{model}: missing B or dry reload in slope-2" for model in (158, 47) if model not in verified)
        stage.expect(not wrong, "; ".join(wrong) or "each gun reloads by hand, and nothing else does")
