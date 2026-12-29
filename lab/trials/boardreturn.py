from board_return_trial import BoardReturn


def trial(stage):
    """Require two automatic stereo board exits, a native remount between them and walking afterward."""
    run = BoardReturn(stage)
    start = run.start()
    try:
        run.exit_board(start, "first_exit")
        remounted = run.remount(start["visit"], "remount")
        stage.head()
        stage.pause(0.5)
        run.turn_right()
        before = run.read("second_exit_start")
        stage.expect(before["visit"] == remounted["visit"], "the remount is still the same board visit")
        run.exit_board(before, "second_exit")
        run.walk()
        run.expect_entry_trace(remounted)
    finally:
        stage.head()
        stage.sim("input clear")
