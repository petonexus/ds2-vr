from truck_measure import Truck, way_in, wrist_over_hint


def trial(stage):
    """Dismount the parked truck, picture the door, check that the way in is on show there, and enter again."""
    Truck(stage, "truck_entry_start")
    rows = []
    stage.note(truck_entry=rows)

    def read(label, action):
        vr = stage.ask("vr", "status")
        driver = (vr.get("vehicle_fade") or {}).get("driver") or {}
        pad = stage.ask("pad", "status")
        actual = (stage.ask("arms").get("held") or {}).get("action")
        if (not Truck.ready(vr) or action != actual or driver.get("camera_set") != (182 if action == 14 else 0) or
                not pad.get("fresh") or any(pad.get(key) != 0 for key in ("buttons", "lx", "ly", "rx", "ry", "lt", "rt"))):
            return None
        row = {key: vr.get(key) for key in ("ride_offer", "ride_hint_frames", "prompt", "prompt_light", "native_prompts",
                                       "vital_frames", "wrist_seen")}
        rows.append(dict(label=label, **row))
        return row

    try:
        start = stage.until("parked and neutral", lambda: read("start", 14), 3)
        stage.press("x", 180)
        stage.until("on foot in stereo", lambda: read("outside", 1), 12)
        stage.head(yaw=90, pitch=-22)
        stage.pause(1.5)  # the mod's own hint waits 0.6 s for the game's
        stage.look("truck_door", full=True)
        door = stage.until("the way into the truck on show at its door", lambda: (r := read("door", 1)) and way_in(start, r) and r, 5)
        stage.note(way_in_by=way_in(start, door))
        if way_in(start, door) == "mod":
            wrist_over_hint(stage, read, door)
        stage.press("x", 185)
        back = stage.until("back in the truck", lambda: read("return", 14), 12)
        stage.expect(back["ride_offer"] == "none", "the truck entry hint clears after the native X action")
    finally:
        stage.hands()
        stage.head()
