from ammo_weapon import AmmoWeapon

FIRING = (.08, 1.34, -.10, 0, 90, 0)
AWAY = (-.25, 1.10, -.10, 0, 60, 0)
UNDER = (.06, 1.32, -.38, 50, 0, -90)  # under the barrel. The drawn hand then goes to the gun's own place


def read(stage):
    held, optics = stage.ask("arms").get("retarget") or {}, stage.ask("gun", "magazine").get("optics")
    return dict(supporting=held.get("supporting"), hold=held.get("support_hold"), optics=optics, current=held.get("current"))


def one(stage, choice):
    row = dict(model=choice["model"], kind=choice["kind"])
    for name, left, grip in (("open", AWAY, 0), ("held", UNDER, 1)):
        stage.hands(left=left, right=FIRING)
        stage.pause(.5)
        stage.sim(f"grip l {grip}")
        stage.pause(.25)
        row[name + "_first"] = read(stage)  # before the game has aimed it for long
        stage.pause(1)
        row[name] = read(stage)
        stage.look(f"gun-{choice['model']}-{choice['slot']}-{name}")
    stage.sim("grip l 0")
    stage.hands(left=AWAY, right=FIRING)  # or the grip that opens the wheel would take the barrel
    stage.pause(.5)
    return row


def trial(stage):
    """Every gun that this scene offers: the open hand, the left hand closed on it and its optics, with a picture of each."""
    wheel = AmmoWeapon(stage)
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.head(0, -34)
        stage.note(guns=(rows := [one(stage, choice) for choice in wheel.offered() if choice["kind"] in ("pistol", "long")]))
        stage.expect(any(row["kind"] == "long" for row in rows), "the scene offers a long gun")
        for row in rows:
            stage.expect(row["kind"] != "long" or row["held_first"]["supporting"] is True, f"gun {row['model']}: the left hand holds it")
    finally:
        stage.sim("input clear")
        wheel.restore()
        stage.weapon(False)
