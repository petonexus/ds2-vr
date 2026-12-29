"""What the way of the head (`own.place`) costs the card."""
import head_way


def trial(stage):
    """A pair costs the card at most 0.3 ms more while pictures go along with the head. Open with DS2VR_OWN_FRAMES=1 DS2VR_EYE_HEIGHT=2016, QUIET."""
    failures = stage.ask("vr", "status").get("xr_failures", 0)
    more = head_way.price(stage)
    stage.note(more=more)
    if more["error"] > head_way.MORE / 2: stage.unknown(f"the visits differ too much to say it: {more}")
    stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failures, "no frame of the headset failed")
    stage.expect(more["timed"] and more["pairs"] > 90, f"every visit was timed and held its pairs: {more}")
    stage.expect(more["ms"] <= head_way.MORE, f"a pair costs the card at most {head_way.MORE} ms more: {more}")
