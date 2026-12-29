from human_ride import Drive


def trial(stage):
    """The lever takes the hand three times out of three, and gas, brakes and reverse leave the lever before the eyes and the hand on it. Scene vehicle."""
    drive = Drive(stage)
    stage.ask("path", "start")
    try:
        drive.settle()
        drive.grasp(lap=.2)
        drive.grasp(lap=.5)  # the left controller is held too, and nobody holds it with an open hand
        drive.grasp(lap=.25, keep=True)
        drive.accelerate()
        drive.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
