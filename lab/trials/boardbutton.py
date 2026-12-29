from board_return_trial import BoardReturn, press_after_board


def trial(stage):
    """Press B 32 times immediately after dismounting in open-ground, with bare hands and Punch on B off. No native strike or displacement."""
    board = BoardReturn(stage)
    before = board.start()
    chosen = stage.ask("panel")["fit"]["punch_on_b"]
    stage.ask("path", "start")
    try:
        stage.ask("panel", "set", "punch_on_b", "0")
        stage.press("x", 180)
        stage.until("a walking camera after the board", lambda: board.ready(board.read("off_board"), 1), 10)
        press_after_board(stage, before["visit"])
        stage.look("after-b")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.ask("panel", "set", "punch_on_b", str(chosen))
