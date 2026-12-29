"""What a pair takes more when the head looks down at soft ground, and whether that grows with the size that the game draws at.
In a headset session (S019, video 7:02 to 7:28) the pace fell to 26 pairs a second while he looked down at sand; with the head
level it was the usual one, and looking down at soil far from any enemy cost as much. The log does not say which pass pays. Coarser shading of the
ground at the sides of the view can only pay if it grows with the size. What does not grow may be triangles, a pass of a fixed size or the processor: this
run does not tell them apart, nor soft ground from any other. For that it runs once more over concrete.
lab/trials/besidecost.py runs this with DS2VR_TRIAL_PICTURES=ground, best in open-ground. Two visits each, level and down in turns, at 80, 100, 100 and 80 % drawn,
so that a card that gets slower or faster in the meantime counts for both alike."""
import statistics

import gpu_meter
import pair_arrivals
from beside_cost import FEWEST, FREE, USUAL
from picture_forms import FIRST

DOWN = -25                 # degrees: he looked 18 to 29 degrees down in the fight
SHARES = (80, 100)
MORE = (100 / 80) ** 2     # the pixels at 100 % for one at 80 %
DEAR = 1.0                 # ms a pair that looking down has to cost here, or this ground is not the kind that is asked about
GROWS, STAYS = .6, .2      # share of what it costs that grows with the size: from the first on it does, below the second it does not, between them nothing is said
SURE = .25                 # of that share, by the error of the visits: beyond it the run says nothing
ORDER = ((80, 0), (80, 1), (100, 1), (100, 0), (100, 0), (100, 1), (80, 1), (80, 0))  # drawn, and whether the head looks down


def run(stage):
    rows = {}

    def status():
        return stage.ask("vr", "status") | {"card_mb": gpu_meter.held(stage)}

    def settle(seconds):
        for _ in range(round(seconds * 4)):
            stage.pause(.25)
            gpu_meter.held(stage)

    def visit(name, down):
        stage.head(0, DOWN * down), settle(1.5)
        seen = [status()]
        for _ in range(10): stage.pause(.4), seen.append(status())
        before = (seen[0].get("pair_load") or {}).get("last_pair") or 0
        waits = [pair.since / 1000 for pair in pair_arrivals.join(seen) if pair.since and pair.number > before]
        last = seen[-1]
        rows[name] = {"ms": round(statistics.fmean(waits), 3) if waits else None, "of": len(waits), "percent": last.get("eye_percent"), "limit": last.get("pair_limit_hz"),
                      "off": last.get("own_frames_off"), "card_mb": max(s["card_mb"] for s in seen), "game_3d": (last.get("game_memory") or {}).get("game_draws_percent"),
                      "sharpness_percent": last.get("sharpness_percent"), "picture_form": last.get("picture_form")}
        stage.note(rows=rows)

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    try:
        stage.ask("set", "picture.form", FIRST), stage.sim(f"refresh {FREE}"), settle(1)
        now = None
        for turn, (share, down) in enumerate(ORDER):
            if share != now: stage.ask("vr", "share", str(share)), settle(3)
            now = share
            visit(f"{share}-{turn}-{down}", down)
    finally:
        stage.sim(f"refresh {USUAL}"), stage.ask("vr", "share", "auto"), stage.neutral()
    if few := [name for name, row in rows.items() if row["of"] < FEWEST]: stage.unknown(f"too few pairs are known in {few}")
    if any(row["picture_form"] != "sharp" or row["off"] for row in rows.values()): stage.unknown("the crisper middle did not stay on")
    if held := {name: row["limit"] for name, row in rows.items() if row["limit"] != 0}: stage.unknown(f"the mod held the pairs at so many a second: {held}")
    if wrong := {name: row["percent"] for name, row in rows.items() if row["percent"] != int(name.split("-")[0])}: stage.unknown(f"not drawn as asked for: {wrong}")
    ms = {share: [[rows[f"{share}-{turn}-{down}"]["ms"] for turn, (drawn, down) in enumerate(ORDER) if (drawn, down) == (share, way)] for way in (0, 1)] for share in SHARES}
    if sum(ms[80][0]) > .97 * sum(ms[100][0]): stage.unknown(f"100 % takes no longer than 80 %: something other than the card sets the pace, {ms}")
    each = {share: [down - level for level, down in zip(*row)] for share, row in ms.items()}  # what looking down costs, twice
    cost = {share: statistics.fmean(two) for share, two in each.items()}
    stage.note(ms=ms, cost={share: round(one, 2) for share, one in cost.items()})
    if cost[80] < DEAR: stage.unknown(f"looking down costs {cost[80]:.2f} ms a pair here: not the ground that is asked about")
    grows = (cost[100] / cost[80] - 1) / (MORE - 1)
    error = sum(abs(two[0] - two[1]) / 2 for two in each.values()) / cost[80] / (MORE - 1)
    stage.note(grows=round(grows, 2), error=round(error, 2))
    if error > SURE: stage.unknown(f"the visits lie too far apart to say it: {grows:.2f} of it grows, give or take {error:.2f}")
    if not -SURE <= grows <= 1 + SURE: stage.unknown(f"{grows:.2f} of it grows with the size, and no more than all and no less than nothing can: something else changed")
    if STAYS <= grows < GROWS: stage.unknown(f"{grows:.2f} of it grows with the size: both pay")
    stage.expect(grows >= GROWS, f"what the ground costs grows with the size that is drawn: {grows:.2f} of it, give or take {error:.2f}")
