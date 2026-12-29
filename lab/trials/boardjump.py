from board_jump import run_board_jump


def trial(stage):
    """On the board, knees a little bent and then up with both arms: one jump. Arms alone are none. Scene open-ground, which starts on the board."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground with a clear route")
    run_board_jump(stage)
