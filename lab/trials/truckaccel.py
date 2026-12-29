from math import dist

from body_measure import point
from truck_measure import Truck


def trial(stage):
    """Accelerate the truck straight ahead: the lever stays before the eyes, and the lever grabs again while it moves."""
    cab = Truck(stage, "truck_accel")
    height = stage.neutral_height()
    stage.ask("path", "start")

    try:
        x, y, z = cab.approach(height)
        stage.pause(.3)
        parked, start = cab.joint_seen(), point(stage, cab.read("parked")[1]["truck"]["position"], "truck")
        stage.sim("trigger r .8")
        worst = 0
        for _ in range(8):
            stage.pause(.2)
            worst = max(worst, dist(cab.joint_seen(), parked))
        stage.expect(worst < .06, f"the lever stays within 6 cm of its place before the eyes while the cab accelerates ({worst:.3f} m)")
        for name in ("moving_grab", "moving_regrab"):
            stage.sim("grip r 0")
            cab.reach(height, (x, y, z))
            stage.pause(.3)
            stage.sim("grip r 1")
            stage.pause(.3)
            cab.read(name + "_close")
            cab.reach(height, (x + .10, y, z))
            stage.pause(.4)
            native = cab.read(name)[1]
            stage.expect(native["steering"] > .20, f"{name}: the lever turns the native stick while the truck moves")
        run = dist(start, point(stage, native["truck"]["position"], "truck"))
        stage.note(accel_run_m=round(run, 2))
        stage.expect(run > 1, f"the truck really drove during the test ({run:.2f} m)")
        stage.look("accelerating")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
