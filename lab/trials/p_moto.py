from human_bike import Ride


def trial(stage):
    """Both hands on the motorcycle's handlebar stay there parked, under gas and brakes, in bends both ways and for a hand out of sight, the eyes stay over the seat, and the watch opens the game's menu there too. Scenes motorcycle, slope and vehicle."""
    ride = Ride(stage)
    stage.ask("path", "start")
    try:
        ride.mount()
        ride.settle()
        ride.look_down()
        ride.grasp()
        ride.ride()
        ride.ride_away()
        ride.let_go()
        ride.verdict()
        ride.menu()
    finally:
        stage.sim("input clear", "hand l valid on")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
