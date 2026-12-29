from truck_measure import Truck
from truck_way import TruckWay


def trial(stage):
    """Out of the parked truck, and in again by a hand that closes at its door: both eyes stay all the way. Scene vehicle."""
    Truck(stage, "hand_entry_start")
    way = TruckWay(stage)
    try:
        way.out()
        way.by_hand()
        way.back_in()
        way.verdict()
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()
