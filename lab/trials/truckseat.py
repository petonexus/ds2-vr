import math

from truck_measure import Truck


def trial(stage):
    """Measure cab eye travel, held analog steering and two recenter clicks at one lower seated pose."""
    cab = Truck(stage, "truck_seat")
    height = stage.neutral_height()
    stage.ask("path", "start")
    try:
        stage.pause(1)
        before = cab.eye("neutral")
        stage.head(y=height, z=-.22)
        cab.steering("lean", 0)
        leaned = cab.eye("leaned")
        stage.expect(abs(leaned[1] - before[1] - .22) < .04, "the eye follows a 22 cm forward lean in the cab")
        stage.stick(.55, 0)
        cab.steering("held_stick", 1)
        stage.pause(.6)
        cab.eye("leaned_steering")
        stage.expect(math.dist(cab.lever("leaned_steering"), cab.lever("leaned")) < .035,
                     "steering keeps the held head within 3.5 cm of its place before the lever")
        stage.stick(0, 0)
        stage.head(y=height)
        cab.steering("straight", 0)
        stage.expect(math.dist(cab.eye("return"), before) < .035, "the neutral cab eye returns within 3.5 cm")
        fit = stage.ask("panel").get("fit")
        stage.head(y=height - .12)
        stage.pause(.45)
        stage.expect(abs(cab.eye("lower")[2] - before[2] + .12) < .035, "the eyes follow the changed physical seat pose")
        cab.recenter("recenter_once", before, capture=True)
        cab.recenter("recenter_twice", before)
        stage.expect(bool(fit) and stage.ask("panel").get("fit") == fit, "the trial leaves all fit values intact")
        cab.look_down(height, fit["truck_seat_cm"])
    finally:
        stage.sim("input clear")
        stage.ask("panel", "close")
        stage.ask("path", "stop")
        stage.head()
