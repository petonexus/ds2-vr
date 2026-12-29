from board_body import BoardBody


def trial(stage):
    """In bends the eyes keep their height, and the body stays under them with its feet on the board. Scene open-ground."""
    if stage.context.get("scene") != "open-ground":
        stage.broken("use the board on open-ground with a clear route")
    body = BoardBody(stage)
    try:
        body.hold("parked", 1, 0, 0)
        stage.head(pitch=-45)
        stage.look("parked-down")
        stage.head()
        for what, seconds, trigger, stick in (("straight", 2.5, .8, 0), ("left", 1.6, .8, -1), ("right", 1.6, .8, 1), ("left", 1, .8, -1),
                                              ("right", 1.6, .8, 1), ("coasting", 2, 0, 0)):
            body.hold(what, seconds, trigger, stick)
        stage.head(yaw=55, pitch=-35)
        stage.pause(.4)
        stage.look("left-down")
        body.hold("looking left", 1.5, .7, -1)
        stage.look("left-down-turning")
        stage.head()
        left = body.leave()
        body.verdict()
        if not left:
            stage.unknown("he did not get off the board in the bend")
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.stick(0, 0)
        stage.head()
