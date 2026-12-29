from human_ride import Dismount


def trial(stage):
    """After a ride turned with the right stick, forward walks where the view looks, and the body faces there. Scene open-ground."""
    run = Dismount(stage)
    start = run.board.start()
    stage.ask("path", "start")
    try:
        run.person.act(.6)
        run.ride((1, 1))
        run.leave(start)
        run.person.act(1.3, walk=(.85, 0))  # the view keeps its direction, so the board lies right ahead and bars the way
        run.person.act(.6, walk=(0, 0))
        run.walk("off the board")
        stage.look("off-the-board")
        run.person.act(.65, turn=(-1, .1))
        run.person.act(.6, turn=(0, 0))
        run.walk("after a turn on foot")
        run.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
