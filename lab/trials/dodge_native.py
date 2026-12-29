from native_control_evidence import dodge_requests, guard_sample, is_dodge, jump_again, jump_sample, wait_on_foot


def trial(stage):
    """Compare the game's directional step with an ordinary jump and prove that the next jump still works. Scene slope-2."""
    try:
        guard_sample(stage, "rest")
        normal, control = jump_sample(stage, "ordinary_jump")
        stage.expect(not is_dodge(normal) and control["rise"] > .15, "the unguarded click produces an ordinary jump")
        wait_on_foot(stage, "landed_after_ordinary")
        if not dodge_requests(guard_sample(stage, "both", left=True, right=True)):
            guard_sample(stage, "released")
            stage.unknown("the two independent native guard sides were not confirmed before the dodge input")
        choice, step = jump_sample(stage, "guarded_step")
        stage.sim("trigger l 0", "trigger r 0")
        wait_on_foot(stage, "landed_after_step")
        guard_sample(stage, "released")
        restored, motion = jump_again(stage, "jump_after_release")
        wait_on_foot(stage, "landed_after_restored")
        guard_sample(stage, "final_neutral")
        stage.expect(not is_dodge(restored) and motion["rise"] > .15, "the next click after release is an ordinary jump again")
        stage.expect(is_dodge(choice), "the guarded click selects a native step request and its matching state")
        stage.expect(step["travel"] > .12 and step["rise"] < control["rise"], "the selected step moves along the ground below the jump control")
    finally:
        stage.sim("input clear")
