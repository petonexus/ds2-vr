from body_measure import BoardExit


def trial(stage):
    """One tap leaves the vehicle. Keep stereo through the board exit and prove a step on foot."""
    exit_view = BoardExit(stage)
    stage.pause(1)
    held, initial = exit_view.read()
    start = exit_view.view(held, initial)
    stage.note(before=start)
    if start != (14, "eyes", True):
        stage.broken(f"start in a parked vehicle in first person, got {start}")
    if exit_view.board and held.get("board") is not True:
        stage.broken("open-ground must start on the board")
    before = exit_view.counters(initial) if exit_view.board else None
    try:
        stage.press("x", 180)
        stage.until("back on foot in first person", lambda: exit_view.view(*exit_view.read()) == (1, "eyes", True), 12)
        for _ in range(20):
            stage.pause(.05)
            if exit_view.board:
                exit_view.read()
        stage.until("the on-foot view to settle", exit_view.settled, 4)
        held, final = exit_view.read()
        after = exit_view.view(held, final)
        stage.note(after=after)
        stage.expect(after == (1, "eyes", True), f"still on foot, got {after}")
        if before is not None:
            end = exit_view.counters(final)
            flat, stereo = (later - earlier for later, earlier in zip(end, before))
            stage.note(flat_or_fading=flat, stereo_unique=stereo)
            if flat < 0 or stereo <= 0:
                stage.unknown("projection counters reset or recorded no new stereo pair")
            stage.expect(flat == 0, f"board exit submitted {flat} flat or fading projections before the view settled")
            exit_view.walk()
            stage.expect(exit_view.counters(exit_view.rows[-1])[0] == before[0], "no flat or fading projection when walking again")
    finally:
        if exit_view.board:
            stage.note(board_exit=exit_view.rows)
