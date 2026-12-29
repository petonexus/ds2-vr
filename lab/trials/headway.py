"""How near the picture is to what the eyes should see while the head goes from side to side, without and with the way it has gone since a pair
was drawn (`own.place`), and whether his sleeves stay as calm."""
import head_way


def trial(stage):
    """The pictures of a leaning head are nearer to the truth with the way of the head than without it, and his sleeves tremble no more. Open with DS2VR_OWN_FRAMES=1."""
    failures = stage.ask("vr", "status").get("xr_failures", 0)
    mean, trembles = head_way.compare(stage)
    stage.note(mean=mean, trembles=trembles)
    for name in head_way.WAYS:
        stage.expect(mean[f"{name} with"] < .8 * mean[f"{name} without"], f"{name}: a fifth less is in the wrong place")
    stage.expect(trembles["slow with"] <= trembles["slow without"] + .2, f"the sleeves of a slow sway tremble no more than before: {trembles}")
    stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failures, "no frame of the headset failed")
