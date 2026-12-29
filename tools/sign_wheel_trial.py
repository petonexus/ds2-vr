"""A sign put down from the wrist wheel (#184), on a copy of a save: Actions, Sign, one of the signs, the closing hand.

A call for help asks other players for things and is never put down here: only signs of the first view are chosen, and that has none."""
from action_trial import Actions
from wheel_trial import on_wheel

SIGN, HELP, LATEST = 208, 5, 0  # core::SlotOf(WheelAction::Sign), core::SignGroup


def signs(answer):
    """Number, kind and refusal of each, as `sign status` says them."""
    return [tuple(map(int, row.split(":"))) for row in (answer.get("signs") or "").split()]


def status(stage):
    return stage.ask("sign", "status")


def on_signs(stage):
    answer = stage.ask("gun", "equipment")
    return answer if answer.get("open") and answer.get("tab") == "signs" and answer.get("models") else None


def to_signs(stage, wheel, seen):
    """The wheel at its Actions, the closing hand on Sign, and the signs in the same wheel. The hand opens again at the end."""
    page = wheel.open()
    if SIGN not in page["slots"]:
        seen["status"] = status(stage)
        stage.unknown(f"the wheel does not offer Sign here: {seen['status']}")
    wheel.wheel.aim(on_wheel(page["slots"].index(SIGN), len(page["slots"])))
    stage.pause(.2)
    stage.sim("grip r 1")
    stage.until("the signs in the same wheel", lambda: on_signs(stage), 3)
    stage.pause(.4)
    first = on_signs(stage)
    stage.expect(first and status(stage)["asked"] == seen["before"]["asked"], "the hand that is still closed takes no sign")
    stage.sim("grip r 0")
    stage.pause(.3)
    return first


def next_view(stage, old):
    stage.press("a", 120)
    page = stage.until("the next kind of signs", lambda: (now := on_signs(stage)) and now["group"] != old["group"] and now, 3)
    stage.pause(.3)
    return page


def run(stage):
    if not stage.context.get("scene_sha256"):
        stage.broken("only on a copy of a save: the sign that this puts down stays in it")
    stage.context["restore_private_scene"] = True
    stage.ask("set", "idea.sign", "1")
    wheel = Actions(stage)
    seen = wheel.seen
    seen["before"] = before = status(stage)
    if not before.get("hooked"):
        stage.broken(f"the mod has no hold of the game's signs: {before}")
    try:
        page = to_signs(stage, wheel, seen)
        listed = status(stage)
        rows = {number + 1: (group, refusal) for number, group, refusal in signs(listed)}
        seen["listed"] = {"count": listed.get("count"), "named": listed.get("named"), "first": page["slots"]}
        stage.look("signs")
        stage.expect(page["group"] == LATEST and len(page["slots"]) <= 8 and not any(rows[slot][0] == HELP for slot in page["slots"]),
                     f"eight at most, and no call for help among them: {page}")
        stage.expect(listed.get("named") == listed.get("count"), f"the game names each of its signs: {seen['listed']}")
        views, now = [page["group"]], page
        while len(views) < 7:
            now = next_view(stage, now)
            views.append(now["group"])
            stage.look(f"signs-{now['group']}")
            if now["group"] == LATEST: break
        seen["views"] = views
        stage.expect(len(set(views)) > 2 and views[-1] == LATEST, f"A goes round the kinds and comes back: {views}")
        free = [i for i, refusal in enumerate(now["refused"]) if not refusal]
        if not free:
            stage.unknown(f"the game refuses every sign of the first page here: {now}")
        index = free[-1]  # not the first, so that it is seen to come first the next time
        slot = seen["chosen"] = now["slots"][index]
        stage.expect(rows[slot][0] != HELP, "never a call for help")
        wheel.wheel.aim(on_wheel(index, len(now["slots"])))
        stage.look("sign-lit")
        stage.sim("grip r 1")
        stage.pause(.35)
        stage.sim("grip r 0")
        wheel.wheel.leave()
        stage.expect(not wheel.wheel.page(), "the choice shuts the wheel")
        after = seen["after"] = stage.until("the game's word on the sign", lambda: (told := status(stage))["result"] in ("stands", "refused", "not now", "too late") and told, 8)
        stage.expect(after["asked"] == before["asked"] + 1 and after["taken"] == before["taken"] + 1 and after["result"] == "stands",
                     f"one sign is asked for, taken and stands: {after}")
        stage.expect(after["world"] == before["world"] + 1, f"the world has one more: {before['world']} and {after['world']}")
        stage.head(pitch=-35)
        stage.pause(1.5)
        stage.look("the-sign")
        stage.head()
        again = seen["again"] = to_signs(stage, wheel, seen | {"before": after})
        stage.expect(again["slots"][0] == slot, f"the one that was used is the first by now: {again['slots']}")
    finally:
        wheel.rest()
        stage.ask("set", "idea.sign", "0")
