"""The window that a recorder takes gets the headset's picture, while the head turns and frames are made up in between."""
import math


def trial(stage):
    """Open the game with DS2VR_OWN_FRAMES=1: the headset's picture is then drawn on another queue than the game's."""
    def recording():
        return stage.ask("vr", "status").get("recording", {})

    stage.head()
    stage.ask("set", "record.window", "1")
    stage.pause(2)
    first, failed, began = recording(), stage.ask("vr", "status").get("xr_failures", 0), stage.clock()
    while (t := stage.clock() - began) < 6:
        stage.sim_sample(f"head pose 0 1.7 0 {35 * math.sin(math.tau * .3 * t)} 0 0")
        stage.pause(.004)
    last = recording()
    stage.note(first=first, last=last)
    stage.look("recorded", full=True)
    stage.ask("set", "record.window", "0")
    stage.expect(last.get("copied", 0) > first.get("copied", 0) + 60, "the recording window gets the headset's picture")
    stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failed, "no frame of the headset failed")
