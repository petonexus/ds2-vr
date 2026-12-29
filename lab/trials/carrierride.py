from carrier_ride import CarrierRide


def trial(stage):
    """On top of the floating carrier the pictures show his own body, the carrier and its load, still and on the way. Scene slope-2."""
    ride = CarrierRide(stage)
    stage.weapon(False)
    stage.hands()
    try:
        ride.find()
        stage.look("beside")
        before = ride.seen("beside")
        ride.get_on()
        stage.head(pitch=-60)
        stage.pause(1.5)
        stage.look("down-still")
        still = ride.seen("still")
        stage.stick(0, .8)
        stage.pause(1.5)
        stage.look("down-on-the-way")
        stage.head(pitch=-20)
        stage.pause(.3)
        stage.look("ahead")
        way = ride.seen("on the way")
        stage.stick(0, 0)
        stage.expect(still["eyes"] and way["eyes"], f"both eyes stay all the way: {ride.rows}")
        stage.expect(way["kept"] > still["kept"] > before["kept"], f"the carrier under him keeps from fading: {ride.rows}")
    finally:
        stage.sim("input clear")
        stage.stick(0, 0)
        stage.head()
        ride.get_off()
