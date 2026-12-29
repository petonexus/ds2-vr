from given_gun import give, put_back, wheel_of
from scope_picture import seen

FIRING, SNIPER = (.08, 1.34, -.10, 0, 90, 0), 24  # no saved scene has one, so the game makes it in the place of a long gun


def trial(stage):
    """B with rounds left, while the grip still aims the sniper rifle: the scope closes, so that the hands and the belt are seen."""
    wheel, marks, rumble = wheel_of(stage), {}, []  # its scene is loaded again after it: the magazine may lie on the ground
    try:
        give(stage, SNIPER)
        stage.weapon(True) or stage.unknown("the game drew no weapon")
        wheel.find(SNIPER, "long")
        stage.hands(right=FIRING)
        stage.pause(1)
        marks["closed"] = seen(stage)
        stage.sim("grip r 1")
        for _ in range(8):  # what the hand feels while it only aims, and how strongly
            stage.pause(.5)
            rumble.append([(stage.state().get("hapticR") or {}).get(key) for key in ("applied", "amplitude")] + [stage.ask("rumble")])
        marks["open"] = seen(stage)
        stage.sim("btn b press 150")
        for name in ("soon", "later"):
            stage.pause(1)
            marks[name] = seen(stage)
        stage.look("lowered")
        stage.note(**marks, rumble=rumble, magazine=stage.ask("gun", "magazine").get("place"))
        stage.expect(marks["open"]["frames"] - marks["closed"]["frames"] > 30, "the scope is open before")
        stage.expect((marks["closed"]["rounds"] or 0) > 0 and marks["later"]["shots"] == marks["closed"]["shots"], "with rounds left")
        stage.expect(marks["later"]["frames"] == marks["soon"]["frames"], "it closes for the reload, though the button is held")
    finally:
        put_back(stage)
