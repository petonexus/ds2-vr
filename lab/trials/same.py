def trial(stage):
    """With no distance between the eyes and equal lenses both eyes show the same picture, within the noise of the scene."""
    stage.sim("fov 45 45 45")  # outer, up and down, inner: the headset's own lenses are mirrored and would differ even with no distance
    stage.ask("set", "eyes.separation", "0")
    stage.pause(1)  # the mod takes the new lens by itself within a few frames
    stage.look("eyes", same=True)
    stage.sim("fov profile")
