"""Match attacks at the native reducer and verify the corresponding recorded blood loss."""
import math

from native_control_evidence import guard_result, guard_sample, wait_on_foot


def vector(values):
    return isinstance(values, list) and len(values) == 4 and all(
        type(value) in (float, int) and math.isfinite(value) for value in values)


def same_attack_reduced(neutral, guarded):
    a, b, c, d = neutral.get("before"), neutral.get("after"), guarded.get("before"), guarded.get("after")
    return (type(neutral.get("kind")) is int and neutral["kind"] == guarded.get("kind")
            and all(map(vector, (a, b, c, d))) and math.dist(a, b) <= .001 and math.dist(a, c) <= .001
            and not (neutral.get("left") or neutral.get("right")) and (guarded.get("left") or guarded.get("right")) is True
            and all(after <= before + .001 for before, after in zip(c, d))
            and any(before - after > .001 for before, after in zip(c, d)))


def blood_value(readings):
    gauge = readings.get("blood") or {}
    value, maximum = gauge.get("current"), gauge.get("maximum")
    if (readings.get("ok") is not True or any(type(v) not in (float, int) or not math.isfinite(v) for v in (value, maximum))
            or not 0 <= value <= maximum or maximum <= 0):
        return None
    return value, maximum


def same_blood(a, b):
    return a[1] == b[1] and abs(a[0] - b[0]) <= .001 * a[1]


def stopped(hit):
    return vector(hit.get("after")) and all(abs(value) <= .001 for value in hit["after"])


def impact(stage, label, guarded=False):
    baseline = stage.ask("arms", "guard")
    if baseline.get("ok") is not True or type(baseline.get("count")) is not int:
        stage.unknown("no verified native guard damage probe")
    before = blood_value(stage.ask("vitals"))
    if before is None:
        stage.unknown("need native blood before the impact")
    end = stage.clock() + 5
    report, recovery, after = baseline, [], None
    try:
        while stage.clock() < end:
            stage.pause(.1)
            report = stage.ask("arms", "guard")
            if report.get("ok") is not True:
                stage.unknown("the native guard damage probe lost its actor")
            if report.get("count", 0) > baseline["count"]:
                break
        if report.get("count", 0) == baseline["count"]:
            stage.unknown("no native incoming attack arrived during this phase")
        if guarded:
            stage.sim("trigger l 0", "trigger r 0")
        settled = False
        end = stage.clock() + 3
        while not settled and stage.clock() < end:
            stage.pause(.17)
            readings = stage.ask("vitals")
            # Read the hits last. A second one that lands during the blood read must not pass for the first.
            report = stage.ask("arms", "guard")
            if report.get("ok") is not True or report.get("count") != baseline["count"] + 1:
                stage.unknown("the impact was replaced or followed by another before the blood read")
            recovery.append(readings)
            value = blood_value(readings)
            settled = bool(value and after and same_blood(value, after) and not same_blood(value, before))
            after = value
        if after is None:
            stage.unknown("the native blood gauge did not return after the reaction")
        observed = [hit for hit in report.get("hits", []) if hit["serial"] > baseline["count"]]
    finally:
        stage.note(**{label: {"guard": report, "blood_before": before, "blood_after": after, "recovery": recovery}})
    if len(observed) != 1 or report["count"] != baseline["count"] + 1:
        stage.unknown("need one isolated native incoming attack during each comparison")
    if before[1] != after[1] or after[0] > before[0]:
        stage.unknown("blood capacity or recovery changed during the impact")
    if not settled and not (same_blood(after, before) and stopped(observed[0])):
        # A late gauge and a hit without damage look the same. Only a reducer that let nothing through tells them apart.
        stage.unknown("the blood gauge did not move and settle after the native hit")
    return observed[0], before[0] - after[0]


def run_guard_impact(stage):
    try:
        guard_sample(stage, "impact_neutral")
        normal, loss = impact(stage, "unguarded_hit")
        wait_on_foot(stage, "recovered_from_hit", transient=(25,))
        if guard_result(guard_sample(stage, "impact_guard", left=True, right=True)) != (True, True):
            stage.unknown("both native guard sides must be observed before the guarded attack")
        guarded, guarded_loss = impact(stage, "guarded_hit", guarded=True)
        wait_on_foot(stage, "recovered_from_guarded_hit", transient=(25,))
        guard_sample(stage, "impact_released")
        if normal.get("kind") != guarded.get("kind") or not all(map(vector, (normal.get("before"), guarded.get("before")))):
            stage.unknown("the attacks did not have the same native type and readable input")
        if math.dist(normal["before"], guarded["before"]) > .001:
            stage.unknown("the attacks did not have equivalent pre-reduction channels")
        stage.expect(same_attack_reduced(normal, guarded), "the native guard classifier and reducer agree on the paired attacks")
        stage.expect(loss > 0 and 0 <= guarded_loss < loss, "the guarded hit removes less native blood than the matching control")
    finally:
        stage.sim("input clear")
