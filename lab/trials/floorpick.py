from body_measure import FloorPickup, camera


def trial(stage):
    """Bend, pause and lift the same floor piece at two speeds, with the tracked eye and native wrist. On foot with cargo."""
    pick = FloorPickup(stage)
    neutral = stage.neutral_height()
    stage.ask("path", "start")
    try:
        before = pick.prepare()
        standing = camera(stage)
        stage.note(standing=standing, standing_native=stage.ask("arms").get("held"))
        for pace, steps, pause in (("slow", 8, .22), ("fast", 4, .08)):
            before = pick.lift_at(neutral, standing, pace, steps, pause, before)
    finally:
        stage.note(lift=pick.lift)
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.head()
        stage.hands()
