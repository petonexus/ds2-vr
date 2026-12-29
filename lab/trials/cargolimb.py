import sys

sys.path.insert(0, "tools")
from cargo_hands import against_arm, cargo, hip_places, open_hand, show, take_off  # noqa: E402


def trial(stage):
    """A small piece held against the left upper arm stays there when the hand opens, also while he looks at it. One that the game has no room for goes down. The hand that closes at the one on the arm takes it off again. Before that each empty hand closes at its hip. Slope-2, with cargo on the back."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    height = stage.neutral_height()
    places = hip_places(stage)
    stage.expect(places == ["canteen", "holster", "elsewhere"], f"a hand that closes at the hips is at the canteen and at the holster: {places}")
    away = {"left": (-.25, height - .85, 0, 0, 0, 0), "right": (.25, height - .5, -.45, 0, 0, 0)}
    tried = []
    while len(tried) < 5:  # the arm takes only small pieces, and the back gives whatever is on top
        found = against_arm(stage, away)
        tried.append(found)
        stage.note(tried=tried)
        stage.expect(found["against"] == "left arm", f"the piece lies against the arm: {found['against']}")
        if found["fits"]:
            show(stage, "left arm", "-held")
            still = cargo(stage)["cargo"]["right"]["rests"]
            stage.expect(still == "left arm", f"it would stay there, also with the head turned: {still}")
        found.update(open_hand(stage))
        stage.note(tried=tried)
        stage.expect(not found["kept"], f"the open hand is empty after {found['emptied_s']} s")
        put_on = found["put_on_then"] - found["put_on"]
        stage.expect(put_on == bool(found["fits"]), f"it is on the arm if it fits, and else on the ground: {put_on}")
        if found["fits"]:
            stage.hands(**away)
            show(stage, "left arm", "-stays", 3.2)  # the game fades what hangs before the eyes after one second
            hand, held = take_off(stage, away, found)
            stage.note(off={"before": found["off_body"], "hand": hand, "held": held})
            stage.expect(held and hand["held_id"] == found["held_id"] and hand["off_body"] == found["off_body"] + 1,
                         f"the hand that closes at it takes it off the arm ({hand['last_refusal']}, {hand['held_id']} for {found['held_id']})")
            open_hand(stage)
            return stage.expect(not cargo(stage)["held"]["cargo_right"], "and it goes down when that hand opens")
    stage.unknown("the game had no room on the arm for any piece from this back")
