from math import dist
from truck_lever import Lever
def trial(stage):
    """Exercise the right-hand lever and native Stick in the parked truck. Review the glove in both eyes."""
    cab = Lever(stage)
    move = cab.move
    stage.ask("path", "start")
    try:
        stage.sim("input clear")
        move(.62)
        cab.steering("away", 0)
        stage.sim("grip r 1")
        cab.steering("outside", 0)
        move(.39)
        cab.steering("closed_approach", 0)
        stage.sim("grip r 0")
        move()
        cab.steering("open", 0)
        stage.sim("grip r 1")
        cab.steering("grab", 0)
        grasp = cab.mark("grab")
        for name, x, depth, sign in (("forward", .27, -.35, 0), ("back", .27, -.15, 0),
                                     ("right", .39, -.25, 1), ("centre", .27, -.25, 0), ("left", .15, -.25, -1)):
            move(x, depth)
            cab.steering(name, sign)
            cab.attached(name, grasp)
        stage.sim("grip r 0")
        move(.60)
        cab.steering("release", 0)
        stage.expect(dist(cab.mark("release"), grasp) > .10, "release leaves the cap with the tracked hand")
        stage.look("released")
        move()
        cab.check_fingers()
        stage.sim("grip r 1")
        cab.steering("regrasp", 0)
        move(.37)
        cab.steering("new_grab", 1)
        stage.look("right_grip")
        cab.held_as_he_does()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
