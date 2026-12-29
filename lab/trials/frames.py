def trial(stage):
    """Without a frame-generation layer the headset gets a frame whenever it asks, the last pair again when the game drew none."""
    stage.head()
    stage.pause(1)  # the eyes settle, and DLSS with them
    first = stage.ask("vr", "status")
    stage.pause(4)
    last = stage.ask("vr", "status")
    pairs, frames, repeated = (last[key] - first[key] for key in ("pairs", "frames", "frames_repeated"))
    stage.note(pairs=pairs, frames=frames, repeated=repeated, frame_generation=last.get("frame_generation"))
    stage.expect(last.get("frame_generation") is False, "no frame-generation layer is loaded in this game")
    stage.expect(pairs > 0, f"the game drew {pairs} new pairs in 4 s")
    without = frames - pairs  # the frames the headset showed with no pair of their own
    if without < 5:
        stage.unknown(f"the game drew a pair for each of the {frames} frames shown: there was nothing to repeat")
    stage.expect(repeated >= without - 3, f"{repeated} of the {without} frames with no new pair showed the last image again")
