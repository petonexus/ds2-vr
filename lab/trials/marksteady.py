import json

EAR = (-0.14, 1.66, 0.07, 0, 70, 0)  # the left grip beside the ear of a head at 1.7 m


def trial(stage):
    """While the head turns, the game's own markings go by the head they were placed for, and not by that of the older picture under them. Scene slope-2, open-ground or flock."""
    status = lambda: stage.ask("vr", "status")
    stage.hands(left=EAR)
    stage.sim("grip l 1")
    stage.until("the markings to come", lambda: status()["native_marks"], 3)
    stage.pause(1)
    rows = {}
    try:
        for name, speed in (("still", 0), ("slow", 20), ("quick", 60)):
            stage.sim("head pose 0 1.7 0 30 0 0", *([f"head orbit {-speed} 1500"] if speed else []))
            stage.pause(.3)
            rows[name] = []
            for _ in range(20):
                rows[name].append(status().get("marks_apart_mdeg"))
                stage.pause(.03)
            stage.head()
            stage.pause(.5)
        stage.note(marks_apart_mdeg=rows)
        stage.sim("head pose 0 1.7 0 15 0 0", "head orbit -30 2500")
        stage.pause(.3)
        stage.burst(24)
        burst = [json.loads(path.read_text(encoding="utf-8")) for path in sorted(stage.folder.glob("rest_f*.json"))]
        stage.note(burst=[[one["frameIndex"], one["head"]["ypr"][0], [layer["pose"] for layer in one["layers"] if layer["type"] == "quad"]] for one in burst])
        stage.look("marks")
    finally:
        stage.head()
        stage.sim("grip l 0")
        stage.hands()
    known = [one for name in rows for one in rows[name] if one is not None and one >= 0]
    stage.expect(len(known) > 30, "the markings name the head they were placed for")
