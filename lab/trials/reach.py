import math

# The right grip from the neutral eyes (right, up, back), its yaw pitch roll, the pitch of a head that watches it, and where
# the elbow belongs from the shoulder: outward, forward and up, each from the least to the most in metres.
ANY = (-1, 1)
AT = {"front": ((0.17, -0.45, -0.4), (0, 70, 0), -25, (ANY, (0, 1), (-1, -0.05))),
      "hip": ((0.25, -0.8, 0), (0, 10, 0), -60, ((-1, 0.17), (-1, -0.03), (-1, -0.02))),
      "overhead": ((0.25, 0.3, -0.15), (0, 160, 0), 40, ((0, 1), ANY, (0.05, 1))),
      "across": ((-0.1, -0.35, -0.25), (60, 80, 0), -45, ((-1, 0.05), (0, 1), (-1, -0.05))),
      "behind": ((0.2, -0.1, 0.1), (0, 190, 0), 0, ((0.1, 1), ANY, (-0.03, 1)))}


def put(stage, neutral, place, turn=(0, 70, 0)):
    """Both hands there, the left one mirrored. Gives each elbow and wrist from its shoulder: outward, forward and up."""
    (x, y, z), (yaw, pitch, roll) = place, turn
    stage.hands(left=(-x, neutral + y, z, -yaw, pitch, -roll), right=(x, neutral + y, z, yaw, pitch, roll))
    stage.pause(0.25)
    now = (stage.ask("arms").get("retarget") or {}).get("current") or {}
    if not (now.get("left") and now.get("right")):
        stage.broken("not on foot: the game draws no arms")
    return {side: [[(p - s) * (out, 1, 1)[axis] for axis, (p, s) in enumerate(zip(now[side][joint], now[side]["shoulder"]))]
                   for joint in ("elbow", "wrist")] for side, out in (("left", -1), ("right", 1))}


def trial(stage):
    """Both elbows are in natural places with the hands in front, at the hips, overhead, across and behind, and never jump."""
    neutral = stage.neutral_height()
    for name, (place, turn, watched, natural) in AT.items():
        nod = math.radians(watched)  # a head nods about its neck, 10 cm under the eyes and 8 cm behind them: they move as well
        stage.head(pitch=watched, y=neutral - 0.1 + 0.1 * math.cos(nod) + 0.08 * math.sin(nod), z=0.08 + 0.1 * math.sin(nod) - 0.08 * math.cos(nod))
        now = put(stage, neutral, place, turn)
        stage.look(name)
        stage.note(**{name: {side: [round(100 * v) for v in elbow] for side, (elbow, _) in now.items()}})
        for side, (elbow, _) in now.items():
            stage.expect(all(low <= v <= high for v, (low, high) in zip(elbow, natural)), f"{name}: the {side} elbow is at {[round(v, 2) for v in elbow]}")
    stage.head(y=neutral)
    # From the hips over the front to above the head: how far an elbow goes for each step of its hand.
    way = [put(stage, neutral, (0.2, -0.3 - 0.4 * math.cos(step * math.pi / 24), -0.4 * math.sin(step * math.pi / 24))) for step in range(25)]
    fastest = max(math.dist(a[side][0], b[side][0]) / max(math.dist(a[side][1], b[side][1]), 0.02) for a, b in zip(way, way[1:]) for side in a)
    stage.note(elbow_per_wrist=round(fastest, 2))
    stage.expect(fastest < 2.5, f"no elbow moves more than {fastest:.1f} times as far as its hand")
