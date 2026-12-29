from truck_measure import Truck, local


def trial(stage):
    """Check native reverse from a parked truck using the physical left trigger and the steering lever."""
    cab = Truck(stage, "truck_reverse")
    height = stage.neutral_height()
    stage.ask("path", "start")
    try:
        x, y, z = cab.approach(height)
        cab.steering("parked", 0)
        stage.sim("grip r 1")
        cab.steering("grasp", 0)
        cab.reach(height, (x + .10, y, z))
        start = cab.steering("right", 1)
        stage.sim("trigger l .47")
        motion, previous_at, previous_distance = [], start["tick"], 0
        for _ in range(5):
            stage.pause(.105)
            pad, native = cab.read("reverse")
            stage.expect(100 <= pad["lt"] <= 135 and pad["rt"] == pad["ly"] == 0 and pad["lx"] > 12000,
                         "the left pedal is independent of right-hand steering")
            stage.expect(native["steering"] > .20 and native["angle"] > .10,
                         "the native Stick remains turned under the held lever and reverse pedal")
            distance = local(stage, start["truck"], native["truck"]["position"])[1]
            velocity = 1000 * (distance - previous_distance) / (native["tick"] - previous_at)
            motion.append(dict(tick=native["tick"], native_longitudinal=native["longitudinal"],
                               speed_m_s=velocity, displacement_m=distance))
            previous_at, previous_distance = native["tick"], distance
        stage.sim("input clear")
        stage.note(reverse_motion=motion)
        stage.expect(any(row["native_longitudinal"] < 0 and row["speed_m_s"] < -.10 and row["displacement_m"] < -.15
                         for row in motion), "negative native travel and timed world movement confirm reverse")
        stage.pause(.55)
        pad, native = cab.read("released")
        stage.expect(pad["lt"] == pad["rt"] == pad["lx"] == pad["ly"] == 0 and abs(native["steering"]) < .06,
                     "the pedals and steering release to neutral after reverse")
        stage.look("reverse_release")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
