"""Paired native readback and controller evidence for the two hand firearm trials."""
import math

from body_measure import observe_arms, point, wrist

# The 30 cm fore-end stays in native reach with this firing-hand position.
LONG_RIGHT = (0.02, 1.31, -0.15)
LONG_SIDE = (-0.24, 1.31, -0.15)  # out of reach: a hand that closes right beside the firing one still takes a long gun
LONG_FRONT = (0.02, 1.31, -0.45)
LONG_OFFSET = (0.10, 1.365, -0.45)


def supported_pose(stage, left, right, squeeze):
    stage.hands(left=(*left, 0, 90, 0), right=(*right, 0, 90, 0))
    stage.sim(f"grip l {squeeze}")
    stage.pause(1)
    arms, pose = observe_arms(stage, (1, False))
    return {"retarget": arms["retarget"], "native": arms.get("held"), "gun": stage.ask("gun")["gun"] or {},
            "pad": stage.ask("pad", "status"), "left": wrist(stage, arms, pose, "left"),
            "right": wrist(stage, arms, pose, "right"),
            "native_joints": (arms.get("last") or {}).get("joints"),
            "left_grip": point(stage, pose.get("left_grip"), "tracked left grip from the written pose")}


def check_fore_end(stage, name, left, right, squeeze, weapon, expected):
    sample = supported_pose(stage, left, right, squeeze)
    selected = stage.ask("gun", "slot")
    sample["slot"] = selected
    sample["wrist_to_grip_m"] = math.dist(sample["left"], sample["left_grip"])
    stage.note(**{name: sample})
    gun = sample["gun"]
    stage.expect((selected.get("slot"), selected.get("model"), gun.get("id"), gun.get("kind")) ==
                 (weapon["slot"], weapon["model"], weapon["model"], "long"), "the same offered long gun remains drawn")
    supported, lt = sample["retarget"].get("supporting"), sample["pad"].get("lt")
    if expected:
        ahead = sample["left"][1] - sample["right"][1]
        stage.expect(supported is True and gun.get("state") == 4 and lt > 30,
                     f"{name}: the fore-end closes the support and sends native aim")
        # Model 158 holds it 38.7 cm ahead (its support_hold), a little past the reach of this arm.
        stage.expect(.22 <= ahead <= .40 and sample["wrist_to_grip_m"] < .15,
                     f"{name}: the written left wrist reaches the fore-end near its tracked grip")
    else:
        stage.expect(supported is False and gun.get("state") == 2 and lt == 0,
                     f"{name}: the unsupported grip cannot request aim")
        stage.expect(sample["wrist_to_grip_m"] < .15,
                     f"{name}: the written wrist remains with its own controller")
    return sample["retarget"]["current"]


def check_barrel(stage, centred, offset, released):
    initial, moved, free = (point(stage, pose.get("gun_axis"), "posed long gun axis") for pose in (centred, offset, released))
    grips = [point(stage, pose.get("right_grip"), "fixed firing grip") for pose in (centred, offset, released)]
    stage.expect(all(math.dist(grips[0], grip) <= .015 for grip in grips[1:]), "keep the firing hand still over the transfer")
    stage.expect(moved[0] - initial[0] > .13 and moved[1] - initial[1] > .08,
                 "the displaced fore-end hand leads the barrel right and up")
    stage.expect(math.dist(initial, free) < .025, "opening the fore-end hand returns aim to the fixed firing hand")


def fire_supported(stage, weapon):
    before = stage.ask("gun", "ammo")
    if not before.get("available") or not before.get("consumes_rounds") or not before.get("loaded"):
        stage.unknown("the fore-end case needs a ready native round")
    first = stage.ask("gun")
    try:
        stage.sim("trigger r pull 50")
        stage.until("the supported weapon to fire", lambda: stage.ask("gun")["own"] > first["own"], 2)
    finally:
        stage.sim("trigger r 0")
    stage.pause(.7)
    after = stage.ask("gun", "ammo")
    stage.note(fore_end_shot={"before": before, "after": after})
    stage.expect(after.get("available") and (before.get("model"), after.get("model")) == (weapon["model"],) * 2
                 and before.get("instance") == after.get("instance") and before.get("state") == after.get("state") == 4
                 and before.get("support") is after.get("support") is True
                 and after.get("loaded") == before["loaded"] - 1 and after.get("reserve") == before.get("reserve")
                 and after.get("shots") == before["shots"] + 1, "one supported shot consumes one native round from the same weapon")

def held_trigger_transfer(stage, weapon):
    # Physical input and accepted pad requests share the XR view tick in gun_controls.
    trigger, grip, aim_request, fire_request = 2, 4, 32, 64
    before = stage.ask("gun", "ammo")
    if (not before.get("available") or not before.get("consumes_rounds") or not before.get("loaded")
            or before.get("support") is not True):
        stage.unknown("the transfer requires a ready, supported firearm with a consuming magazine")
    stage.ask("gun", "rays", "start")
    try:
        initial = stage.ask("vr", "status").get("gun_controls") or {}
        # Allow another native update after the pad first accepts fire, then preserve a measured RT-only interval.
        stage.sim("grip l squeeze 50", "trigger r pull 75")
        stage.pause(.7)
        final = stage.ask("vr", "status").get("gun_controls") or {}
        rays = stage.ask("gun", "rays")
        after = stage.ask("gun", "ammo")
    finally:
        stage.ask("gun", "rays", "stop")
    stage.note(held_trigger_transfer={"before": before, "after": after, "initial": initial, "final": final, "rays": rays})
    start, end = initial.get("recent") or [], final.get("recent") or []
    new = final.get("count", 0) - initial.get("count", 0)
    if not start or not 0 < new < len(end) or end[-1 - new] != start[-1]:
        stage.unknown("controller history lost the beginning of the held-trigger transfer")
    window = end[-1 - new:]
    if window[0][1] & (trigger | grip) != grip:
        stage.unknown("the transfer begins without confirmed support and an open firing trigger")
    opening = next((i for i in range(1, len(window)) if window[i - 1][1] & grip and not window[i][1] & grip), None)
    if opening is None or any(not entry[1] & trigger for entry in window[1:opening + 1]) or opening == 1:
        stage.unknown("no continuous physical trigger through the support opening")
    if window[-1][1] & trigger:
        stage.unknown("the timed physical trigger has not released")
    requests = sum(bool(right[1] & fire_request and not left[1] & fire_request)
                   for left, right in zip(window, window[1:]))
    stage.expect(requests == 1, "one accepted trigger edge across release of the fore-end")
    stage.expect(all(mask & aim_request for _, mask in window[opening:] if mask & trigger),
                 "native aim persists through the support release until the firing trigger opens")
    hits = rays.get("records") or []
    stage.expect(rays.get("count") == 1 and len(hits) == 1 and rays.get("rejected") == 0
                 and hits[0].get("id") == weapon["model"] and hits[0].get("supported") is True
                 and window[1][0] <= hits[0].get("input", 0) <= hits[0].get("tick", 0) < window[opening][0],
                 "the one native round is fired while the fore-end is still held")
    stage.expect(after.get("available") and after.get("model") == before.get("model") == weapon["model"]
                 and after.get("instance") == before.get("instance") and after.get("shots") == before["shots"] + 1
                 and after.get("loaded") == before["loaded"] - 1 and after.get("reserve") == before.get("reserve"),
                 "the held trigger transfer must consume just the original shot")
