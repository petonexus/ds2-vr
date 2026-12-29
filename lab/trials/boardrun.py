import os
from contextlib import nullcontext

from card_window import Capture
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
        with Capture(stage) if os.environ.get("DS2VR_TRIAL_CARD") == "1" else nullcontext() as capture:
            if capture and capture.run:
                ride.sample(0)
            try:
                for pressure in (.52, 1.0, .75, 0.0):
                    ride.throttle(pressure)
            finally:
                if capture and capture.run:
                    stage.sim("trigger r 0")
        ride.finish()
        stage.look("coasting")
        if capture:
            if capture.run:
                stage.pause(8)
            ride.card(capture)
        if views:
            ride.stationary("end")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.note(board_run=ride.rows)
