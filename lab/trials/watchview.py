from watch_trial import Finger


def trial(stage):
    """Beside the game's menu a finger on the watch presses View, once for each touch, and a label there says so. The touch that opened the menu from the world presses nothing more, and neither does one with a trigger down. Scene interior."""
    stage.context["restore_private_scene"] = True  # View may leave a filter on the map
    finger = Finger(stage)
    stage.look("before")
    finger.menus.opens(finger.menus.touched)
    stage.expect(finger.goes("still there", .02, 1.2) == [], "the touch that opened the menu presses nothing in it")
    stage.expect(finger.goes("off", .25) == [], "nor does the finger that leaves")
    stage.expect(len(finger.label("label")) == 1, "a label hangs at the wrist")
    stage.expect(finger.goes("touch", .02, 1.5) == ["view"], f"a new touch presses View once and never Start: {finger.rows}")
    stage.picture("after-view", full=True)  # beside label: what the page does with it
    stage.expect(finger.goes("off again", .25) == [], "and nothing as it leaves")
    stage.expect(finger.goes("trigger", .02, fist_l=(0, .6)) == [], "a hand that does something else presses nothing")
    stage.expect(finger.goes("off with it", .25, fist_l=(0, 0)) == [], "nor as it opens")
    stage.expect(finger.goes("once more", .02) == ["view"], f"the next touch presses it again: {finger.rows}")
    finger.menus.closes()
    stage.look("after")
