import math

from body_measure import body_mark, context


def trial(stage):
    """Compare original and written joints to the tracked eye on foot or on the board. Review the collar in both eyes."""
    expected = context(stage.ask("arms"))
    menu = stage.ask("menu")
    if (expected not in ((14, True), (1, False)) or not menu.get("known") or not menu.get("ready") or menu.get("pages") != []):
        stage.broken("requires a confirmed walker or board and no menu")
    center = stage.neutral_height()
    poses = [("front", 0, 0, 0), ("down_15", 0, -15, 0), ("raised", 0, 5, 0),
             ("sleeve_left", 60, -30, 0), ("sleeve_right", -60, -45, 0), ("parked_55", 0, -55, 0),
             ("parked_72", 0, -72, 0), ("bend", 0, -72, .35), ("return", 0, 0, 0)]
    marks, last = {}, 0
    stage.ask("path", "start")
    try:
        for name, yaw, pitch, depth in poses:
            stage.head(yaw=yaw, pitch=pitch, y=center - depth, z=-depth / 2)
            hand = (.21, .06, -.28) if name == "raised" else (.36, -.4, .03) if pitch < -50 else (.2, -.2, -.38)
            x, y, z = hand
            stage.hands(left=(-x, center + y - depth, z, 0, 45, 0), right=(x, center + y - depth, z, 0, 45, 0))
            stage.pause(1.5 if name == "return" else .5)
            stage.look(name)
            marks[name] = body_mark(stage, expected, last)
            last = marks[name]["source"]["tick"]
        front, end = marks["front"]["eye"], marks["return"]["eye"]
        stage.expect(abs(front[2] - end[2]) <= .01, "the repeated posture restores height within 1 cm")
        stage.expect(math.dist(front[:2], end[:2]) <= .02, "the repeated posture restores horizontal position within 2 cm")
    finally:
        stage.note(body_trace=marks)
        stage.ask("path", "stop")
        stage.head(y=center)
        stage.hands()
