def trial(stage):
    """The sky and the far ground stay put in the world in each eye: at known turns of the head, and while it turns."""
    stage.head()
    stage.look("ahead")
    stage.pause(2)
    stage.look("still", turned="ahead")  # what the clouds do by themselves in that time
    for yaw in (10, 20, -10):
        stage.head(yaw=yaw)
        stage.look(f"yaw{yaw:+d}".replace("+", "l").replace("-", "r"), turned="ahead")
    stage.head(yaw=-30)
    stage.pause(1)
    stage.sim("head orbit 60 2000")  # degrees a second: the look comes near straight ahead, while the head still turns
    stage.look("turning", turned="ahead")
    stage.pause(2)
    stage.head()
    stage.look("back", moved="turning")
