import math
import shutil

from human_melee import GUARD, REST, Bout
from quick_punch import action, throw


def capture(stage, name, punch):
    count = 32
    view = stage.state()["recommendedViews"][0]
    folder = stage.sim_folder / "capture"
    tag = f"{stage.folder.name}-{name}"
    failures = stage.state()["captureFailures"]
    stage.sim(f"capture size {view['width'] // 3} {view['height'] // 3}", f"capture tag {tag}", f"capture next {count}")
    punch()
    stems, _ = stage.arrived(folder, tag, failures, count)
    for index, stem in enumerate(stems):
        for suffix in ("_left.png", "_right.png", ".json"):
            shutil.move(folder / (stem + suffix), stage.folder / f"{name}_{index:02d}{suffix}")
        (folder / (stem + "_sbs.png")).unlink(missing_ok=True)


def run(stage):
    """Two lent punches with a powered glove. Load a scene with the glove worn and an enemy at the same reach from either hand."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if action(stage) != 1 or stage.ask("gun").get("gun"):
        stage.broken("start on foot with the power glove worn and no weapon in hand")
    bout, rows = Bout(stage), {}
    stage.note(glove=rows)

    def punch(side, name):
        stage.until("the previous blow is over", lambda: action(stage) == 1, 5)
        bout.person.act(.35, l=GUARD["l"], r=GUARD["r"], fist_l=(1, .9), fist_r=(1, .9))
        before, fists = stage.ask("fists", "glove"), stage.ask("fists", "status")
        capture(stage, name, lambda: throw(bout, (0,), side))
        bout.person.act(.6, l=REST["l"], r=REST["r"], fist_l=(0, 0), fist_r=(0, 0))
        after, end = stage.ask("fists", "glove"), stage.ask("fists", "status")
        rows[name] = dict(thrown=end["thrown"] - fists["thrown"], lent=end["all"].get("lent", 0) - fists["all"].get("lent", 0),
                          effects=[b - a for a, b in zip(before["effects"], after["effects"])],
                          hits=[b - a for a, b in zip(before["hits"], after["hits"])], damage=after["sphere_damage"])

    try:
        punch("r", "right")
        punch("l", "left")
    finally:
        stage.sim("input clear")
        stage.hands()

    left, right = rows["left"], rows["right"]
    if any(row["thrown"] != 1 or row["lent"] != 1 for row in rows.values()):
        stage.unknown(f"the simulator did not supply one lent punch of each hand: {rows}")
    if not any(left["effects"] + right["effects"]):
        stage.unknown(f"no powered glove effect was seen at the verified call site: {rows}")
    stage.expect(left["effects"] == [1, 0] and right["effects"] == [0, 1], f"each lent punch spawns one effect on its own joint: {rows}")
    if left["hits"] != [1, 0] or right["hits"] != [0, 1]:
        stage.unknown(f"need one confirmed hit per hand for damage comparison: {rows}")
    a, b = left["damage"][0], right["damage"][1]
    if a == b == -1:
        stage.unknown("both sweeps defer to the native move; actual damage must be observed on the opponent")
    stage.expect(a > 0 and math.isclose(a, b, rel_tol=1e-6), f"the native hit sweeps receive equal damage for both hands: {rows}")
