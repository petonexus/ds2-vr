import re

from leaf_pair import UNEVEN, look, uneven

WAYS = (0, 1, 0, 1)  # there and back: wind and light change by themselves
COUNT = re.compile(r"leaves: in 300 frames (\d+) plants of the second eye had a place, (\d+) none, (\d+) found no room; the game asks for (\d+) of (\d+)")


def trial(stage):
    """Grass up to 14 m is as sharp in one eye as in the other while the left eye's plants bend in places of their own. Scene open-ground."""
    log = stage.sim_folder / "profile" / "AppData" / "Local" / "ds2vr" / "ds2vr.log"
    counts = lambda: COUNT.findall(log.read_text(encoding="utf-8", errors="replace"))
    y = stage.neutral_height()
    stage.hands(left=(-.25, y - .56, -.04, 0, 70, 0), right=(.25, y - .56, -.04, 0, 70, 0))
    stage.head(25, -20)
    places = []
    for i, way in enumerate(WAYS):
        stage.ask("set", "leaves.own", "0")  # a new count starts with every change
        stage.pause(1)
        before = len(counts()) if log.exists() else 0
        stage.ask("set", "leaves.own", str(way))
        stage.pause(3)
        if way and log.exists():  # not in the tests of the trials
            stage.until("the count of the plants with a place", lambda: len(counts()) > before, 30)
            places.append([int(n) for n in counts()[-1]])
        stage.look(f"leaves{i}", full=True)
    stage.ask("set", "leaves.own", "1")
    rows = [look(stage.folder, f"leaves{i}") for i in range(len(WAYS))]
    seen = [uneven(row) for row in rows]
    stage.note(ways=list(WAYS), uneven=seen, bands=rows, places=places)
    stage.head()
    stage.hands()
    if None in seen:
        stage.unknown("too few plants were found in both eyes to compare them")
    for bent, still, full, *_ in places:
        stage.expect(bent > 0, f"the left eye's plants have places of their own: {bent} with, {still} without, {full} found no room")
    for way, number in zip(WAYS, seen):
        if way:
            stage.expect(number < UNEVEN, f"the plants are as sharp in the right eye as in the left: uneven {number}, at most {UNEVEN}; as the game does it {seen[0]}")
