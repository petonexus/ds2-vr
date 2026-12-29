import json
import os
from statistics import median

from scene_trip import trip


def trial(stage):
    """The game keeps fewer textures while a pair is drawn, follows `textures.cap`, and has its own number again. DS2VR_OWN_FRAMES=1.
    It wants a store that is full: put it last in an opening that saw many scenes, or DS2VR_TRIAL_VISIT=vehicle,flock goes to those first. The first step is long: the rest moves by 500 MB after a load."""
    seen, places = {}, [name for name in os.environ.get("DS2VR_TRIAL_VISIT", "").split(",") if name]

    def store(way, most, seconds):
        stage.ask("set", "textures.cap", str(most))
        rows = seen[way] = []
        for turn in range(seconds):
            stage.sim(f"head pose 0 1.7 0 {(0, 120, 240)[turn % 3]} -10 0")
            stage.pause(1)
            now = stage.ask("vr", "status")
            rows.append({"used": now["game_memory"]["used_mb"], "pairs": now["pairs_per_second"]} | now["texture_store"])
        stage.sim("head pose 0 1.7 0 0 -10 0"), stage.pause(1)
        stage.picture(way, full=True)

    try:
        for name in places:
            trip(stage, name)
            store(name, 0, 6)
        for way, most, seconds in (("full", 0, 36), ("ours", 4500, 18), ("low", 3500, 12), ("ours-again", 4500, 12), ("games", 0, 12)):
            store(way, most, seconds)
    finally:
        (stage.folder / "store.json").write_text(json.dumps(seen, indent=1), encoding="utf-8")
        stage.ask("set", "textures.cap", "0")  # no neutral() here: with VR off no simulator is there to take it, and that hid the real error twice
    kept, used = ({way: median(row[name] for row in rows[-6:]) for way, rows in seen.items()} for name in ("kept_mb", "used"))
    slow = {way: sum(row["pairs"] < 25 for row in rows) / len(rows) for way, rows in seen.items()}
    stage.expect([rows[-1]["most_mb"] for rows in seen.values()][-5:] == [6000, 4500, 3500, 4500, 6000], "the cap follows the number, and the game's own comes back")
    stage.expect(kept["ours"] <= 4600 and kept["low"] <= 3600, "the game keeps no more than it is given")
    stage.expect(max(slow["ours"], slow["low"], slow["ours-again"]) <= slow["full"], "no more slow seconds than with the game's own number")
    if kept["full"] <= 4600:
        stage.unknown("so little is kept here that nothing had to go")
    still = sorted(row["used"] for row in seen["full"][-9:])
    if still[-1] - still[0] > (kept["full"] - kept["ours"]) / 2 > 0:
        stage.unknown(f"the card did not stand still with the game's own number: {still[0]} to {still[-1]} MB")
    stage.expect(used["full"] - used["ours"] > (kept["full"] - kept["ours"]) / 2, "what the store lets go comes back to the card")
