from action_trial import PHOTO, Actions
from stage import lens_of, rise_of

WRIST = (-0.1, 1.45, -0.4, 0, 0, 0)  # the left hand before the eyes of a head at 1.7 m


def trial(stage):
    """Photo in the wheel's Actions counts down in the view, puts one picture of the world into Pictures three seconds later and shows it at the left wrist, twice, and the headset goes on meanwhile. Scene slope-2."""
    it, status = Actions(stage), lambda: stage.ask("vr", "status")
    stage.hands()
    stage.pause(2)  # the gloves come in and the arms rise: a photo is compared with the view of hands at rest
    try:
        record = stage.picture("eye", full=True)
        plain = it.eye("eye", record), lens_of(record)[:2], rise_of(record)
        for name in ("photo", "photo-again"):
            before, first = it.photos(), status()
            it.choose(PHOTO)
            chosen = stage.clock()
            stage.pause(1)
            stage.look(f"{name}-count")
            it.new_photo(name, before, plain)
            stage.expect(stage.clock() - chosen > 2.5, f"{name}: the arm had time to go down")
            stage.hands(left=WRIST)
            stage.pause(1)
            stage.look(f"{name}-wrist")
            last = status()
            shown = {key: last[key] - first[key] for key in ("photo_count_frames", "photo_card_frames")}
            it.seen[f"{name} shown"] = shown
            stage.expect(shown["photo_count_frames"] > 60, f"{name}: the view counts down: {shown}")
            stage.expect(shown["photo_card_frames"] > 30, f"{name}: the photo stands at the left wrist: {shown}")
            stage.hands()
            stage.expect(last["pairs"] > first["pairs"], "the headset goes on")
            stage.expect(len(it.photos()) == len(before) + 1, f"{name}: one file for one choice")
        stage.look("after")
    finally:
        it.rest()
