"""Sky and vegetation around one slow turn, judged from what each picture says of its own lenses and pose."""
from picture_pose import equal_lenses, turn_cover
from post_trial import walk_to_field


def compare_turn(stage):
    walk_to_field(stage, 42)
    original = stage.baseline["eyes.separation"]
    observed = {}
    stage.note(field_views=observed)

    def take(name, zero=True):
        status = stage.ask("vr", "status")
        mm = status.get("separation_mm")
        if status.get("state") != "eyes" or mm is None or (zero and abs(mm) > .5):
            stage.unknown(f"eye separation not confirmed at {name}")
        record = stage.picture("field-" + name, full=True)
        if equal_lenses(record) is not zero:
            stage.unknown(f"{name} was not shown through the {'equal lenses' if zero else 'lenses of the headset'}")
        observed[name] = dict(pairs=status.get("pairs"), separation=mm, frame=record.get("frameIndex"), turn=turn_cover(record))
        return record

    take("stereo", False)
    try:
        stage.ask("set", "eyes.separation", "0")
        stage.sim("fov 49 55 49")
        for key, yaw, pitch in (("first", 0, 0), ("repeat", 0, 0), ("above", 0, 52), ("left", 15, 0), ("right", -15, 0)):
            stage.head(yaw=yaw, pitch=pitch)
            stage.pause(1.25)
            take(key)
        stage.sim("head orbit 15 2400")
        stage.pause(.95)
        # The turn starts at -15 degrees and ends at 21. At either end the head is at rest.
        if not -14 < take("moving")["head"]["ypr"][0] < 20:
            stage.unknown("the head was not turning in the moving picture")
        stage.pause(2)
        stage.head()
        for key in ("rest", "settled", "late"):
            stage.pause(1.25)
            take(key)
    finally:
        try:
            stage.sim("fov profile")
        finally:
            stage.ask("set", "eyes.separation", str(original))
            stage.head()
    stage.pause(1.25)
    take("return", False)
    stage.expect(abs(observed["stereo"]["separation"] - observed["return"]["separation"]) <= .5,
                 "the final pair uses the original lens separation")
    turn = observed["moving"]["turn"]
    stage.expect(turn and turn["clearance_deg"] >= -.01, "a slow turn draws past both edges and covers all four corners")
