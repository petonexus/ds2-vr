import math
from body_measure import rolling_pose

SIDES = (("left", -1), ("right", 1))  # and which way is outward for each
LOOKS = {-90: "palm_up", 0: "thumbs_up", 90: "palm_down"}


def grip(roll):
    """The resting grip (fingers forward, thumb up) turned about the forearm as yaw pitch roll: positive turns the right thumb inward."""
    a, p = math.radians(roll), math.radians(70)
    return (math.degrees(math.atan2(math.sin(a) * math.sin(p), math.cos(p))), math.degrees(math.asin(math.cos(a) * math.sin(p))),
            math.degrees(math.atan2(-math.sin(a), math.cos(a) * math.cos(p))))


def elbows(stage, neutral, roll, samples):
    """Both grips 40 cm in front of the eyes and 45 cm under them, rolled palm-down by this much. Gives each elbow from its shoulder."""
    stage.hands(left=(-0.17, neutral - 0.45, -0.4, *grip(-roll)), right=(0.17, neutral - 0.45, -0.4, *grip(roll)))
    stage.pause(0.25)
    now = rolling_pose(stage, samples, roll, [grip(-roll), grip(roll)])
    return {side: [(p - s) * (out, 1, 1)[axis] for axis, (p, s) in enumerate(zip(now[side]["elbow"], now[side]["shoulder"]))] for side, out in SIDES}


def trial(stage):
    """Rolling the controllers palm-down takes the elbows up and out, palm-up in and down, and they follow the roll without a jump."""
    way, samples = {}, []
    stage.note(roll_samples=samples)
    neutral = stage.neutral_height()
    for roll in range(-90, 91, 15):
        way[roll] = elbows(stage, neutral, roll, samples)
        if roll in LOOKS:
            stage.look(LOOKS[roll])
            stage.note(**{LOOKS[roll]: {side: [round(100 * v) for v in elbow] for side, elbow in way[roll].items()}})
    stage.note(left_by_roll=[[roll, *(round(100 * v) for v in elbow["left"])] for roll, elbow in way.items()])
    for side, _ in SIDES:
        (up_x, _, up_z), (x, _, z), (down_x, _, down_z) = (way[roll][side] for roll in LOOKS)
        stage.expect(down_x > x + 0.02 and down_z > z + 0.03, f"{side}: palm-down is {100 * (down_x - x):.0f} cm out and {100 * (down_z - z):.0f} cm up from thumbs-up")
        stage.expect(up_x < x - 0.02 and up_z < z, f"{side}: palm-up is {100 * (up_x - x):.0f} cm out and {100 * (up_z - z):.0f} cm up from thumbs-up")
        stage.expect(up_x > -0.02, f"{side}: palm-up leaves the elbow {100 * up_x:.0f} cm out, and not through the chest")
        jump = max(math.dist(way[a][side], way[b][side]) for a, b in zip(sorted(way), sorted(way)[1:]))
        stage.expect(jump < 0.04, f"{side}: the elbow moves {100 * jump:.0f} cm for 15 degrees of roll")
