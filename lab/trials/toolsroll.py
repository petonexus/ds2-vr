from both_hands_trial import both_hands, look, one_hand, turned
from placement_trial import LADDER_MODELS, ToolWheel

AT, LEFT = (.2, .1, -2.4), (-.75, .1, -2.3)
ONE = {"level": (0, 0), "rolled-45": (45, 0), "rolled-90": (90, 0), "tipped-up": (0, 12), "tipped-down": (0, -12), "level-again": (0, 0)}


def trial(stage):
    """What a ladder's preview does while the hand rolls and tips over one spot, and where it goes with both hands. It lays nothing."""
    wheel, seen = ToolWheel(stage), {}
    wheel.ready()
    if wheel.held():
        stage.unknown("start with empty hands")
    try:
        wheel.equip_first(LADDER_MODELS, "ladder")
        wheel.close()
        stage.head(pitch=-17)
        stage.hands(right=one_hand(AT))
        stage.sim("trigger r 0", "trigger l 1")
        stage.until("the ladder's first preview", lambda: (stage.ask("gun", "placement").get("placement") or {}).get("preview_position"), 8)
        for name, (roll, tip) in ONE.items():
            stage.hands(right=one_hand(AT, roll, tip))
            seen[name] = look(stage, name)
        stage.ask("set", "ladder.both", "1")
        stage.sim("grip l 1", "grip r 1")
        for name, at in (("both", AT), ("both-left", LEFT)):
            stage.hands(**both_hands(at))
            seen[name] = look(stage, name)
        shown = all(row["preview_position"] and row["preview_axes"] for row in seen.values())
        stage.note(ladder_aim=seen, against_level={name: turned(seen["level"], row) for name, row in seen.items()} if shown else None)
        if not shown or turned(seen["level"], seen["level-again"])["metres"] > .1:
            stage.unknown("the preview did not stand still or was not there each time: another spot, please")
        aside = turned(seen["both"], seen["both-left"])
        stage.expect(aside["metres"] > .3, f"the preview goes along when both hands turn to the left: {aside}")
    finally:
        stage.ask("set", "ladder.both", "0")  # first, for hands that open without the trigger lay it
        stage.pause(.5)
        stage.sim("trigger l 0", "grip l 0", "grip r 0")
        stage.pause(.5)
        stage.ask("set", "ladder.both", "1")  # as the mod starts it
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands again", lambda: not wheel.held(), 5)
