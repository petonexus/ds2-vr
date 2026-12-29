import math
from weapon_support import supported_pose
HAND = (0.1, 1.4, -0.4)  # the right grip in metres, the head at 1.7: the gun in that hand points ahead at pitch 90
NEAR, FAR = (0.05, 1.4, -0.4), (-0.2, 1.1, -0.1)  # the left grip beside the right one, where it takes a pistol; and at rest


def hold(stage, left, grip):
    sample = supported_pose(stage, left, HAND, grip)
    stage.note(support_pose=sample["retarget"], support_native=sample["native"], support_gun=sample["gun"], support_pad=sample["pad"])
    return (round(math.dist(sample["left"], sample["right"]), 2), sample["gun"].get("state"),
            sample["pad"].get("lt"), round(math.dist(sample["left"], sample["left_grip"]), 2))


def trial(stage):
    """Verify a pistol takes support only beside the gun, fires, and puts the written wrist back at the tracked grip on release."""
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        far = hold(stage, FAR, 1)
        stage.expect(far[0] > 0.2 and far[1] != 4, f"a left grip closed away from the gun does nothing (apart, state, lt): {far}")
        hold(stage, NEAR, 0)
        near = hold(stage, NEAR, 1)
        stage.expect(near[1] == 4, f"a left grip closed beside the gun aims it (apart, state, lt): {near}")
        stage.expect(near[0] <= 0.15, f"and puts the left hand on the gun: {near}")
        before = stage.ask("gun")
        stage.sim("trigger r 1")
        for _ in range(30):
            if (now := stage.ask("gun"))["own"] > before["own"]:
                break
            stage.pause(0.1)
        stage.sim("trigger r 0")
        if now["calls"] <= before["calls"]: stage.unknown(f"the gun sent no bullet for a pull (gun {now['gun']})")
        stage.expect(now["own"] > before["own"], f"the right trigger fires the gun: own {before['own']} to {now['own']}")
        stage.expect((free := hold(stage, FAR, 0))[1] != 4 and free[3] < 0.15, f"opening the grip lets the gun go, the left hand back at its controller: {free}")
    finally:
        try: stage.sim("input clear")
        finally: stage.weapon(False)
