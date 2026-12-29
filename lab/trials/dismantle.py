from human_bike import Ride


def trial(stage):
    """Both sticks held beside the parked motorcycle of the scene slope take it apart in his eyes, in the private copy.
    The truck of the scene vehicle has cargo on it, so there the hold says why not and opens nothing."""
    ride = Ride(stage)
    stage.ask("path", "start")
    try:
        ride.walk_beside(to_ride=False)
        apart = ride.taken_apart()
        stage.note(offers=stage.ask("arms", "inputs").get("offers"))
        if not apart:
            stage.unknown("the game says nothing of taking this vehicle apart")
        if not apart["disabled"]:  # first as he did it on 2026-12-23: let go after one second of the three
            then = ride.let_go_early()
            stage.expect(not any(row["pages"] and row["state"] == "eyes" for row in then), f"a terminal that lets itself be seen is on its flat page: {then}")
            stage.expect(ride.on_foot() and ride.taken_apart(), "and the motorcycle still stands there")
        rows = ride.hold_sticks(1.6 if apart["disabled"] else 3.8)
        stage.expect(all(row["state"] == "eyes" and row["first"] for row in rows), f"the picture stays in his eyes: {rows}")
        stage.expect(not any(row["pages"] for row in rows), f"no menu opens: {rows}")
        stage.pause(2.5)
        stage.look("after")
        if apart["disabled"]:
            stage.expect(not any(row["start"] for row in rows), f"and the game gets no button that it would refuse: {rows}")
            stage.expect(not stage.ask("menu").get("pages"), "nor does a menu open as he lets go")
            return
        stage.expect(any(row["start"] for row in rows), f"the game gets the button: {rows}")
        stage.until("first person again", ride.on_foot, 12)
        left = ride.parked()
        stage.note(left=left)
        stage.expect(not left or left["m"] > 5, f"the motorcycle is gone from before him: {left}")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
