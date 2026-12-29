from truck_measure import Truck
from truck_way import TruckWay


def trial(stage):
    """Get out of the parked truck, walk a step, and get in again: both eyes stay all the way out. Scene vehicle."""
    Truck(stage, "truck_exit_start")
    way = TruckWay(stage)
    try:
        way.out()
        way.back_in()
        way.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
