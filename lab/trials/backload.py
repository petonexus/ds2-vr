def trial(stage):
    """What he wears on his back and arms goes out of the way of a look over either shoulder, and is whole ahead and below. Scene vehicle."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    seen, hips = {}, dict(left=(-.28, .98, 0, 8, 0, 0), right=(.28, .98, 0, -8, 0, 0))
    stage.note(backload=seen)
    try:
        for name, yaw, pitch, hands in (("ahead", 0, -5, hips), ("left", 95, -20, hips), ("right", -95, -20, hips), ("down", 0, -65, hips),
                                        ("reached", 95, -20, hips | dict(right=(-.22, 1.42, -.1, 90, 0, 0)))):
            stage.head(yaw=yaw, pitch=pitch)
            stage.hands(**hands)
            stage.pause(1.5)
            fade = stage.ask("vr", "status").get("vehicle_fade") or {}
            seen[name] = {key: fade.get(key) for key in ("backpack", "load", "pieces")} | {"aside_deg": (fade.get("gloves") or {}).get("aside_deg")}
            stage.look(name)
    finally:
        stage.head()
        stage.hands()
    back = {name: [row for row in now["pieces"] or [] if row["back"]] for name, now in seen.items()}
    if not back["ahead"]:
        stage.broken("he carries nothing on his back")
    stage.expect(all(row["why"] != "no box on him" for rows in back.values() for row in rows), f"the mod knows where all of it is: {back}")
    stage.expect(all(row["light"] == 1 for row in back["ahead"]), f"behind him it is whole: {back['ahead']}")
    racks = {name: [row for row in now["pieces"] or [] if row.get("arm")] for name, now in seen.items()}
    if not racks["ahead"]:
        stage.broken("he wears no rack on an arm")
    stage.expect(all(row["left"] == 1 for name in ("ahead", "down") for row in racks[name]), f"on his arms it is whole as he looks ahead or down: {racks}")
    for name in ("left", "right"):
        close = [row for row in seen[name]["pieces"] if row["light"] < .5]
        stage.expect(any(row.get("arm") == name for row in close), f"over the {name} shoulder the rack on that arm is in the way: {racks[name]}")
        stage.expect(all(row["left"] <= row["light"] + .01 for row in close), f"and all that is in the way goes: {close}")
    taken = [row for row in racks["reached"] if row["arm"] == "left"]
    stage.expect(any(row["hands_cm"][1] <= 35 for row in taken), f"the right hand is at the rack on his left arm: {taken}")
    stage.expect(all(row["left"] == 1 for row in taken if row["hands_cm"][1] <= 35), f"and what it reaches for stays whole: {taken}")
