"""Whether a hand that turns over fast has fewer dots in the mod's own pictures when it goes its own way from pair to pair (`own.hands`)."""
import os
import statistics

import hand_turn


def trial(stage):
    """A hand that turns over in 0.11 s has a third fewer dots with its own way than without. The pictures are kept: nothing may be doubled. DS2VR_OWN_FRAMES=1."""
    failures = stage.ask("vr", "status").get("xr_failures", 0)
    if "DS2VR_TRIAL_REPLAY" in os.environ:  # as he really did it (hand_turn.his): the pictures are judged by eye alone
        rows = hand_turn.compare(stage, turns=4, turned=hand_turn.his)
        stage.expect(all(row["shown"] == hand_turn.HIS for found in rows.values() for row in found), f"every picture of his own turn came: {rows}")
        return stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failures, "no frame of the headset failed")
    rows = hand_turn.compare(stage)
    mean = {name: round(statistics.fmean(row["mean"] for row in found), 1) for name, found in rows.items()}
    each = [a["mean"] - b["mean"] for a, b in zip(rows["without"], rows["with"])]
    error = statistics.stdev(each) / len(each) ** .5
    stage.note(mean=mean, less=round(statistics.fmean(each), 1), error=round(error, 1), arms_log=stage.ask("vr", "status").get("arms_log"))  # (the log: read by eye)
    if mean["without"] < 5:
        stage.unknown(f"this hand has no dots to begin with: {mean}")
    stage.expect(mean["with"] <= .67 * mean["without"] and statistics.fmean(each) > 2 * error, f"a third fewer dots: {mean}, {error:.1f} off at most")
    stage.expect(stage.ask("vr", "status").get("xr_failures", 0) == failures, "no frame of the headset failed")
