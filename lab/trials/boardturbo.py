from board_jump import run_board_turbo


def trial(stage):
    """On the board, a crouch with the trigger down turns the turbo on and standing up turns it off. The speeds are noted. Scene open-ground, which starts on the board."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground, whose road is known")
    run_board_turbo(stage)
