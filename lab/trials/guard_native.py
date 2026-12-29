from native_control_evidence import guard_result, guard_sample


def trial(stage):
    """Compare each native trigger, both, and release against the game's independent guard and strap flags. Scene slope-2."""
    try:
        guard_sample(stage, "rest")
        left = guard_sample(stage, "left", left=True)
        guard_sample(stage, "after_left")
        right = guard_sample(stage, "right", right=True)
        guard_sample(stage, "after_right")
        both = guard_sample(stage, "both", left=True, right=True)
        guard_sample(stage, "released")
        if [guard_result(flags) for flags in (left, right, both)] != [(True, False), (False, True), (True, True)]:
            stage.unknown("the native guard flags did not confirm the left, right and bilateral trigger states")
    finally:
        stage.sim("input clear")
