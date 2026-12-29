from truck_measure import Truck
from truck_way import TruckWay


def trial(stage):
    """Jump off the truck at full speed, get up and walk: both eyes stay all the way, over his own body. Scene vehicle."""
    Truck(stage, "truck_jump_start")
    way = TruckWay(stage)
    try:
        way.jump()
        way.walk()
        way.jumped()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
