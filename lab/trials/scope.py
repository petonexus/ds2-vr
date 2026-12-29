from given_gun import give, given_back, put_back, wheel_of
from scope_picture import is_scope, measure, one_shot, reload, seen

FIRING, ASIDE = ((.08, 1.34, -.10, 0, pitch, 0) for pitch in (90, 84))  # the circle's middle looks six degrees lower
SNIPER = 24  # no saved scene has one, so the game makes it in the place of a long gun of this save copy


def trial(stage):
    """The scope of a sniper rifle on a save copy: closed, open, open on another point, shot through, closed again and reloaded."""
    wheel, marks = wheel_of(stage), {}
    try:
        give(stage, SNIPER)
        stage.weapon(True) or stage.unknown("the game drew no weapon")
        stage.head(0, 0)
        wheel.find(SNIPER, "long")
        stage.hands(right=FIRING)
        stage.pause(1)
        stage.look("closed")
        marks["closed"] = seen(stage)
        stage.sim("grip r 1")
        for name, pose, pull in (("open", FIRING, 0), ("aside", ASIDE, 0), ("shot", ASIDE, 1)):
            stage.hands(right=pose)
            stage.sim(f"trigger r {pull}")
            stage.pause(1)
            marks[name] = seen(stage) | {"picture": measure(stage, name)}
        stage.sim("trigger r 0", "grip r 0")
        stage.pause(.8)
        marks["left"] = seen(stage)
        stage.look("closed-again")
        after, reloads = seen(stage), reload(stage, marks)
        stage.note(**marks, after=after, pair=stage.ask("view", "pair").get("ended"))
        frames = [marks[name]["frames"] for name in ("closed", "open", "aside", "shot")]
        stage.expect(all(after - before > 30 for before, after in zip(frames, frames[1:])), "it stays open while the button is held")
        stage.expect(all(is_scope(marks[name]["picture"]) for name in ("open", "aside")), "one round picture, black around it, in both eyes")
        stage.expect(one_shot(marks), "one pull is one shot, and only aiming is none and shakes no hand")
        stage.expect(after["frames"] == marks["left"]["frames"], "and closes with the button")
        stage.expect(reloads, "the last round closes it, though the button is held")
    finally:
        put_back(stage)
    given_back(stage)
