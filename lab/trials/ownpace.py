"""How evenly the game's pairs come and the headset's pictures move on, and which threads work: standing, turning by stick, walking, and with more for the card."""
import json
import os

import pair_arrivals

COUNTS = ("frames", "pairs", "own_made", "own_plain", "own_beyond", "own_stood", "own_gaps", "own_no_motion", "skipped", "frames_repeated", "xr_failures", "pair_waits", "pair_wait_us")
KEPT = ("pair_load", "threads", "display_period_ns", "display_pulses")
SCALE = "render_scale_percent"


def trial(stage):
    """Open the game with DS2VR_OWN_FRAMES=1 for the mod's own frames, or with OFXR to compare the pairs."""
    rows, kept, own = {}, [], os.environ.get("DS2VR_OWN_FRAMES") == "1"
    status = lambda: stage.ask("vr", "status") | {"threads": stage.ask("threads").get("threads")}
    if bool(stage.ask("vr", "status").get("own_frames")) != own:
        stage.unknown("this opening makes its frames another way")

    def part(name, seconds, x=0, y=0):
        stage.stick(x, 0, side="r"), stage.stick(0, y)
        stage.pause(1.5)  # what the pairs before it left behind
        seen, began = [status()], stage.clock()
        while stage.clock() - began < seconds:
            stage.pause(.5)
            seen.append(status())
        rows[name] = {key: seen[-1].get(key, 0) - seen[0].get(key, 0) for key in COUNTS} | {"seconds": round(stage.clock() - began, 2), "own_lead_ms": seen[-1].get("own_lead_ms"), "scale": seen[-1].get(SCALE)}
        rows[name] |= {"arrivals": pair_arrivals.summary(seen)}  # with the three seconds before it
        kept.extend({"part": name} | {key: status.get(key) for key in KEPT} for status in seen)
        stage.note(rows=rows)

    before = stage.ask("panel").get("fit", {}).get(SCALE)
    stage.head(), stage.ask("threads")  # lists them once, before anything is measured
    try:
        for name, scale in (("", before), ("heavy ", 100)):
            stage.ask("panel", "set", SCALE, str(scale))
            for move, x, y in (("still", 0, 0), ("turn", 1, 0), ("walk", 0, 1), ("back", 0, -1)):
                part(name + move, 6 if y == 0 else 3, x, y)
    finally:
        stage.ask("panel", "set", SCALE, str(before))
        stage.neutral()
        (stage.folder / "pairs.jsonl").write_text("".join(json.dumps(row) + "\n" for row in kept), encoding="utf-8")
    stage.expect(not any(row["xr_failures"] for row in rows.values()), "no frame of the headset failed")
    # A stop of the game's own that is longer than the delay leaves nothing to show but the last picture.
    stage.expect(not own or all(row["frames_repeated"] + row["own_stood"] < 1.5 * row["seconds"] for row in rows.values()), "hardly a picture is shown twice")
