from drink_trial import goes, status


def trial(stage):
    """The closed left hand goes to the mouth twice and the game drinks. Once is not enough, and neither is an open hand or one that closes only at the mouth. Scene slope-2."""
    stage.note(drink=(seen := {"rows": []}))
    before = seen["before"] = status(stage)
    if not before.get("carried") or not before.get("water"):
        stage.unknown(f"no canteen with water on the player: {before}")
    for name, times, closes in (("a hand that comes there once", 1, "before"), ("an open hand", 2, "never"), ("a hand that closes at the mouth", 2, "there")):
        rows = goes(stage, seen, name, times, closes)
        stage.expect(rows[-1]["asks"] == before["asks"], f"{name} asks for no drink: {rows[-1]}")
    rows = goes(stage, seen, "twice", 2, "before")
    after = seen["after"] = status(stage)
    stage.expect(rows[-1]["asks"] == before["asks"] + 1 and any(row["drinks"] for row in rows), f"the fist that comes there twice drinks once: {rows[-1]}")
    stage.expect(min(row.get("left") or 9 for row in rows if row["drinks"]) < .15, "with the canteen in that hand")
    stage.expect(after["water"] < before["water"] and after["walks"], f"the water goes down, and he stands as before: {after}")
