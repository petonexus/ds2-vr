import os

from body_measure import BoardRun


def trial(stage):
    """Record the board camera, pair spacing and speed on open-ground. DS2VR_TRIAL_BOARD_VIEWS=1 compares the road and ground at both stops."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground with a clear route")
    ride = BoardRun(stage)
    stage.ask("path", "start")
    try:
        stage.pause(.35)
        ride.sample(0)
        stage.look("parked")
        ride.sample(0)
        views = os.environ.get("DS2VR_TRIAL_BOARD_VIEWS") == "1"
        if views:
            ride.stationary("start")
        for pressure in (.52, 1.0, .75, 0.0):
            start = len(ride.rows) - 1
            stage.sim(f"trigger r {pressure}")
            for _ in range(30):
                stage.pause(.2)
                ride.sample(pressure)
            ride.section(start, pressure)
        ride.finish()
        stage.look("coasting")
        if views:
            ride.stationary("end")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.note(board_run=ride.rows)
