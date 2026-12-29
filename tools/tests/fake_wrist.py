"""The submitted quad positions for the wrist trial in the fake world."""


def visible(player):
    grip = player.hands[0]
    turned = bool(player.shown == "eyes" and grip and grip[5] > 90)
    looking = player.turned[1] < -30
    return turned and (looking or not player.glances), turned and looking


def diagnostics(player):
    first = 25 if player.vital_frames else None
    return {"submitted": player.vital_frames, "first_eligible_ms": first, "first_valid_ms": first, "first_submitted_ms": first}


def picture(player):
    monitor, panel = visible(player)
    layers = []
    if monitor:
        x, y, z = player.hands[0][:3]
        layers.append({"type": "quad", "sizeM": [0.08, 0.048], "pose": [x - 0.03, y + 0.05, z]})
    if panel:
        layers.append({"type": "quad", "sizeM": [0.567, 0.414], "pose": [-0.3645, 0.808, -0.715]})
    return {"head": {"pos": [0, player.head_y, 0]}, "layers": layers}
