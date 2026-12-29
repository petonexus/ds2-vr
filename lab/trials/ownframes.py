"""The mod's own frames between two pairs, while the head turns, the hands move and the player walks."""
import math
import os

COUNTS = ("frames", "pairs", "own_made", "own_plain", "own_no_head", "own_no_motion", "own_gaps", "own_guides_refused", "own_middles", "xr_failures")
LAST = ("state", "own_frames", "own_middle", "own_card_us", "pair_limit_hz", "eye_width", "eye_height")


def trial(stage):
    """Open the game with DS2VR_OWN_FRAMES=1. Without it, the same moves show what the usual path does."""
    rows = {}

    def part(name, seconds, pose):
        first, began = stage.ask("vr", "status"), stage.clock()
        while (t := stage.clock() - began) < seconds: stage.sim_sample(*pose(t)), stage.pause(.004)
        last = stage.ask("vr", "status")
        rows[name] = {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS} | {key: last.get(key) for key in LAST}
        rows[name]["seconds"] = round(stage.clock() - began, 2)
        stage.note(rows=rows)

    def turn(t):
        a = math.sin(math.tau * .3 * t)  # a look to the side takes the eyes along, up to 23 cm a second
        return (f"head pose {.12 * a} 1.7 0 {35 * a} 0 0",)

    def hands(t):
        a = .25 * math.sin(math.tau * .6 * t)
        return (f"hand l grip pose {a - .12} 1.45 -0.42 10 20 0", f"hand r grip pose {.12 - a} 1.4 -0.38 -10 20 0")

    stage.head()
    part("turn", 6, turn)
    stage.look("turned", full=True)
    stage.head()
    part("hands", 6, hands)
    stage.look("arms", full=True)
    stage.hands()
    stage.stick(0, 1)
    part("walk", 3, lambda t: ("head pose 0 1.7 0 0 0 0",))
    stage.stick(0, 0)
    stage.expect(not any(row["xr_failures"] for row in rows.values()), "no frame of the headset failed")
    if os.environ.get("DS2VR_OWN_FRAMES") == "1":
        stage.expect(rows["turn"]["own_frames"], "the mode is on")
        stage.expect(rows["turn"]["own_made"] > .4 * rows["turn"]["frames"], "a turning head gets frames between the pairs")
        stage.expect(all(r["own_middle"] != "made" or r["own_middles"] >= .98 * (r["own_made"] + r["own_plain"]) for r in rows.values()),
                     "once the dense middle is there, no picture goes without it")
