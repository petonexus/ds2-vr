import math


def nearest(stage):
    return stage.ask("people")["nearest"]


def trial(stage):
    """A person stays in sight in both eyes all the way to touching distance, where the game itself would fade them."""
    stage.ask("people")
    stage.pause(0.5)
    before, person = stage.ask("people"), nearest(stage)
    stage.expect(before["in_sight"], "people are kept in sight while the headset shows the world")
    if not person:
        stage.unknown("nobody near enough in this scene to walk up to")
    yaw, closest, since, end = 0.0, person["m"], stage.clock(), stage.clock() + 25
    stage.stick(0, 0.4)
    while person and person["m"] > 0.6 and stage.clock() - since < 2 and stage.clock() < end:
        yaw += person["left"] / 2  # the body follows the head a little late
        if abs(yaw) > 70:  # rather a turn of the stick than a head looking over the shoulder
            stage.stick(-math.copysign(1, yaw), 0, side="r")
            stage.pause(0.3)
            stage.stick(0, 0, side="r")
            yaw -= math.copysign(45, yaw)
        stage.head(yaw=yaw)
        stage.pause(0.3)
        person = nearest(stage)
        if person and person["m"] < closest - 0.05:
            closest, since = person["m"], stage.clock()
    stage.stick(0, 0)
    stage.pause(1)
    stage.look("close")
    after = stage.ask("people")
    stage.note(closest_m=round(closest, 2), kept=after["kept"] - before["kept"])
    if after["kept"] == before["kept"]:
        stage.unknown(f"the game did not try to fade anyone down to {closest:.2f} m: look at the pictures")
