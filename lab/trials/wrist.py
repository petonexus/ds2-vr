import math

WATCH = (-0.05, 1.25, -0.3, -171, -33, 105)  # forearm across the chest, slightly raised, back of the hand toward the eyes
PALM_UP = (*WATCH[:5], -45)
LOOK = {"yaw": 27, "pitch": -54}

def quads(record, width):
    return [layer["pose"] for layer in record["layers"]
            if layer["type"] == "quad" and abs(layer["sizeM"][0] - width) < 0.01]
def trial(stage):
    """The wrist monitor stays on the left hand, and the orders panel opens only while looking at it."""
    status = lambda: stage.ask("vr", "status")
    stage.until("both eyes", lambda: status()["state"] == "eyes", 30)
    stage.head()
    stage.hands(left=PALM_UP)
    before = status().get("vital_frames", 0)
    stage.hands(left=WATCH)
    stage.until("a submitted wrist reading", lambda: status().get("vital_frames", 0) > before, 3)
    stage.expect(status().get("wrist_monitor", {}).get("submitted", 0) > 0, "a separately counted monitor submission")
    quick = stage.picture("wrist-quick")
    monitor = quads(quick, 0.08)
    stage.expect(len(monitor) == 1 and math.dist(monitor[0], WATCH[:3]) < 0.12, "monitor layer at the wrist")
    stage.expect(not quads(quick, 0.567), "turning the wrist alone does not open the orders panel")
    stage.head(**LOOK)
    stage.pause(0.3)
    reading = stage.picture("wrist-reading")
    panel = quads(reading, 0.567)
    stage.expect(len(panel) == 1 and abs(math.dist(panel[0], reading["head"]["pos"]) - 1.2) < 0.03, "orders panel layer in front")
    stage.expect(quads(reading, 0.08), "monitor remains on the wrist during consultation")
    stage.head()
    moved = (WATCH[0] - 0.04, *WATCH[1:])
    stage.hands(left=moved)
    stage.pause(0.3)
    ahead = stage.picture("wrist-moved")
    after = quads(ahead, 0.08)
    stage.expect(len(after) == 1 and abs(after[0][0] - monitor[0][0] + 0.04) < 0.01, "monitor follows the hand after looking away")
    stage.expect(not quads(ahead, 0.567), "orders panel closes when looking away")
    stage.hands(left=PALM_UP)
    stage.pause(0.25)
    ended = status().get("vital_frames", 0)
    hidden = stage.picture("wrist-hidden")
    stage.expect(not quads(hidden, 0.08) and status().get("vital_frames", 0) == ended, "turning away stops drawing vitals")
    stage.note(wrist_monitor=status().get("wrist_monitor", {}))
    stage.hands()
