import math

HAND = (0.1, 1.4, -0.4)  # the right grip in metres, the head at 1.7: the gun in that hand points ahead, 7 degrees down, at pitch 90


def shoot(stage, yaw, pitch):
    """One pull of the right trigger, aiming, with the right hand turned left by yaw and up by pitch: the bullet it sent."""
    before = stage.ask("gun")
    stage.hands(right=(*HAND, yaw, pitch, 0))
    stage.pause(1)
    stage.sim("trigger r 1")
    for _ in range(30):
        if (now := stage.ask("gun"))["calls"] > before["calls"]:
            break
        stage.pause(0.1)
    stage.sim("trigger r 0")
    if now["calls"] == before["calls"]:  # the game sent no bullet at all: empty, reloading, or not aiming
        stage.unknown(f"the gun sent no bullet for a pull (gun {now['gun']})")
    stage.expect(now["own"] > before["own"], f"the bullet of the player's gun left along the hand ({now})")
    return stage.ask("gun")["last"]


def trial(stage):
    """A gun drawn in the right hand fires along that hand wherever it points, and not where the camera does. Scene slope-2."""
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.sim("trigger l 1")
        ahead, left, up = shoot(stage, 0, 90), shoot(stage, 30, 90), shoot(stage, 0, 120)
        stage.note(ahead=ahead, left=left, up=up)
        stage.look("aimed")
        way = ahead["shot"]
        stage.expect(abs(math.remainder(way["left"], 360)) < 15 and abs(way["up"]) < 25, f"a hand ahead fires ahead: {way}")
        for name, shot, across in (("left", left, "up"), ("up", up, "left")):
            gone, off = (math.remainder(shot["shot"][k] - way[k], 360) for k in (name, across))
            stage.expect(abs(gone - 30) < 4 and abs(off) < 4, f"the hand turned 30 degrees {name}: the bullet went {gone:.0f} {name}, {off:.0f} across")
        if None in (apart := [shot.get("apart") for shot in (left, up)]):
            stage.unknown("the reticle chose no point to compare with")
        stage.expect(min(apart) > 20, f"far from the camera's reticle: {apart[0]:.0f}, {apart[1]:.0f}")
    finally:
        try:
            stage.sim("input clear")
        finally:
            stage.weapon(False)
