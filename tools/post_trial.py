"""Walk from a known gate to a site where a post has actually been built on a test copy."""
import math

from cargo_lane import ground_pose, walk_sample
from placement_commit import run_placement_case
from placement_trial import PCC_MODELS


def walk_to_field(stage, distance):
    """Walk out from the field-04 gate before trying an offered post or bridge. Never turn a restricted site into a placement."""
    if stage.context.get("scene") != "field-04" or not stage.context.get("scene_sha256"):
        stage.unknown("the short walk needs the named gate copy")
    stage.context["restore_private_scene"] = True
    stage.head()
    stage.hands()
    stage.ask("path", "start")
    path = []
    try:
        stage.pause(.6)
        last = ground_pose(stage)
        path.append(last["position"])
        stage.stick(0, .72)
        # Leave the restricted area by the gate, stopping before the obstacle near 138 m.
        for _ in range(244 if distance > 42 else 76):
            last = walk_sample(stage, last, .28)
            path.append(last["position"])
            if math.dist(path[0][:2], path[-1][:2]) >= distance:
                break
            if len(path) > 5 and math.dist(path[-5], path[-1]) < .12:
                stage.unknown("a stationary obstacle on the gate path")
        else:
            stage.unknown("the gate walk did not reach the field")
    finally:
        stage.stick(0, 0)
        stage.note(field_path=path)
        stage.ask("path", "stop")
    stage.pause(1)
    stage.picture("gate-exit")


def build_post(stage, *, bridge=False):
    if not bridge or stage.context.get("scene") not in ("slope", "open-ground"):
        walk_to_field(stage, 131 if bridge else 42)
    built = {}
    run_placement_case(stage, PCC_MODELS, "PCC", 12 if bridge else 3, "place", project=348 if bridge else 341,
                       after_build=lambda _, trial: built.update(trial.proof()))
    return built


def approach_post(stage, built, *, building=True, bridge=False):
    """Approach a freshly witnessed post or foundation. Stop if the body diverges or leaves the ground."""
    target = built.get("entity_position")
    if built.get("project") != (348 if bridge else 341) or not built.get("number") or not target:
        stage.unknown("no typed position for the new field post")
    trace = []
    stage.note(post_approach=trace)
    stage.head()
    stage.hands()
    stage.pause(8)
    stage.ask("path", "start")
    try:
        stage.pause(.5)
        last = ground_pose(stage)
        position, face = last["position"], last["forward"]
        dx, dy = target[0] - position[0], target[1] - position[1]
        distance = math.hypot(dx, dy)
        if not .25 < distance < 4 or abs(target[2]-position[2]) > 1.8 or math.hypot(*face) < .4:
            stage.unknown("the new post is not within the short approach")
        yaw = math.degrees(math.atan2(face[0]*dy - face[1]*dx, face[0]*dx + face[1]*dy))
        stage.head(yaw=yaw, pitch=-10)
        stage.pause(1)
        for _ in range(10):
            offer = stage.ask("vr", "status").get("ride_offer")
            trace.append({"distance": distance, "offer": offer, "position": last["position"], "yaw": yaw})
            if offer not in ("none", "unavailable") or distance <= 1.22:
                break
            stage.stick(0, .50)
            last = walk_sample(stage, last, .18)
            current = math.dist(last["position"][:2], target[:2])
            if current > distance + .12 or abs(last["position"][2] - position[2]) > .65:
                stage.unknown("the short walk moved away from the new post or left its footing")
            distance = current
    finally:
        stage.stick(0, 0)
        stage.ask("path", "stop")
    stage.pause(1)
    seen = []
    kind = "construction" if building else "terminal"
    stage.note(near_post=seen)
    stage.picture("post-approach")
    for i in range(32):
        status = stage.ask("vr", "status")
        inputs = stage.ask("arms", "inputs")
        offer = status.get("ride_offer")
        if not seen or offer != seen[-1]["offer"] or inputs != seen[-1]["inputs"]:
            seen.append({"offer": offer, "inputs": inputs, "elapsed": i * .5})
        if status.get("state") != "eyes" or (inputs.get("ok") and inputs.get("action") != 1):
            stage.unknown("the approach did not end in walkable first person")
        if inputs.get("ok") and offer in (kind + "_hold", kind + "_tap"):
            if distance > 2.7:
                stage.unknown("the post is outside the short interaction range")
            return
        stage.pause(.5)
    stage.picture("post-no-" + kind + "-offer")
    stage.unknown(f"no native {kind} offer within reach of the new post")
