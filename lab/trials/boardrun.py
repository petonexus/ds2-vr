from body_measure import BoardRun


def trial(stage):
    """Observe the camera through 18 s of throttle and 6 s of coasting before any exit on the open-ground board."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground with a clear route")
    ride = BoardRun(stage)
    stage.ask("path", "start")
    try:
        stage.pause(.35)
        ride.sample(0)
        stage.look("parked")
        ride.sample(0)
        for pressure in (.52, 1.0, .75, 0.0):
            stage.sim(f"trigger r {pressure}")
            for _ in range(30):
                stage.pause(.2)
                ride.sample(pressure)
        ride.finish()
        stage.look("coasting")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.note(board_run=ride.rows)
