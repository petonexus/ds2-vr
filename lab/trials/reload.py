def trial(stage):
    """Touching the DLL with VR on brings both eyes back by themselves in under 5 seconds."""
    stage.look("before")
    seconds = stage.swap()
    stage.note(seconds_to_eyes=seconds)
    stage.expect(seconds < 5, f"both eyes were back {seconds} s after the touch")
    stage.look("after")
