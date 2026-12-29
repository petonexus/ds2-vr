"""Use the existing wrist wheel and record the local native hand-grenade action."""
import math

from wheel_push import push_open


WRIST = (-.05, 1.25, -.30, -90, 0, 135)
LOOK = {"yaw": 27, "pitch": -54}


class GrenadeWheel:
    def __init__(self, stage):
        self.stage = stage

    def catalog(self):
        answer = self.stage.ask("arms", "equipment")
        if not answer.get("ok"):
            self.stage.unknown("the local native equipment catalog is unavailable")
        return answer

    @staticmethod
    def item(catalog, target):
        return next((item for item in catalog["items"] if item["slot"] == target["slot"] and item["model"] == target["model"]), {})

    def observation(self, target, phase):
        catalog = self.catalog()
        item = self.item(catalog, target)
        result = {"selected": catalog["selected"], "slot_present": bool(item), "native": self.native(),
                  "active": item.get("grenade_stock"), "stored": item.get("stored_grenade_stock")}
        self.stage.note(**{f"grenade_{phase}": result})
        return result

    def total(self, value, source):
        if not value or any(type(value.get(key)) is not int or value[key] < 0 for key in ("loaded", "reserve")):
            self.stage.unknown(f"the selected grenade's {source} stock is unavailable")
        return value["loaded"] + value["reserve"]

    def stock(self, target, *, exhausted=False):
        catalog = self.catalog()
        item = self.item(catalog, target)
        if not item and exhausted and catalog.get("inventory_coverage") == "complete" and not any(
                item["model"] == target["model"] for item in catalog["items"]):
            return 0
        active = catalog["selected"] == target["slot"]
        key = "grenade_stock" if active else "stored_grenade_stock"
        return self.total(item.get(key), "active" if active else "stored")

    def quiet(self, previous, current, phase):
        self.stage.expect(current["native"]["created"] == previous["native"]["created"], f"{phase} creates no native throwable")
        self.stage.expect(current["native"]["calls"] == previous["native"]["calls"], f"{phase} makes no native launch call")
        self.stage.expect(current["native"].get("armed_requests") == previous["native"].get("armed_requests"),
                          f"{phase} does not enter the native throw method with a pending request")

    def native(self):
        answer = self.stage.ask("arms", "grenade")
        if not answer.get("ok"):
            self.stage.unknown("the local native grenade creation site is unavailable")
        return answer

    def held(self):
        return self.stage.ask("gun").get("gun") or {}

    def candidate(self):
        catalog = self.catalog()
        if catalog["selected"] or self.held():
            self.stage.broken("start on foot with empty hands")
        offers = {row["slot"] for row in catalog["rows"] if row["mapped"] and row["equip_offered"]}
        items = catalog["items"]
        for item in items:
            model, slot = item["model"], item["slot"]
            if (item.get("hand_grenade") is True and model and slot in offers
                    and sum(row["model"] == model and row["slot"] in offers for row in items) == 1):
                return item
        self.stage.unknown("no uniquely identifiable hand grenade has a confirmed equip offer")

    def close(self):
        self.stage.sim("input clear")
        self.stage.stick(0, 0, "r")
        self.stage.head()
        self.stage.hands()
        self.stage.until("the wrist wheel to close", lambda: not self.stage.ask("gun", "equipment").get("open"), 2)

    def highlight(self, target):
        stage = self.stage
        stage.hands(left=WRIST)
        stage.head(**LOOK)
        stage.pause(.35)

        def read(page):
            answer = stage.ask("gun", "equipment")
            return answer if answer.get("tab") == "weapons" and answer.get("page") == page and "models" in answer else None

        page = push_open(stage, "the native item list on the Weapons tab", lambda: read(0))
        stage.pause(.2)
        while target["model"] not in page["models"]:
            if not page.get("more") or page["page"] >= 11:
                stage.unknown("the confirmed native grenade offer is not present on the rendered Weapons pages")
            index = page["page"] + 1
            stage.press("x", 140)
            page = stage.until("the next Weapons page", lambda: read(index), 3)
            stage.pause(.2)
        if page["models"].count(target["model"]) != 1:
            stage.unknown("the Weapons page does not distinguish the grenade copies")
        angle = math.tau * page["models"].index(target["model"]) / len(page["models"])
        stage.stick(math.sin(angle), math.cos(angle), "r")
        stage.pause(.2)
        stage.note(grenade_page=page["page"], grenade_slot=target["slot"], grenade_model=target["model"])

    def equip(self, target):
        self.highlight(target)
        self.stage.press("y", 145)
        self.stage.until("the offered grenade ready in the right hand", lambda: self.ready(target, 2), 5)
        self.close()
        self.stage.expect(self.catalog()["selected"] == target["slot"], "the exact offered grenade slot is selected")

    def refuses(self, target):
        """The wheel still shows a grenade of which none is left. Choosing it brings nothing into the hand and leaves the wheel open."""
        stage, item = self.stage, self.item(self.catalog(), target)
        stage.note(offered_again=bool(item), stored=item.get("stored_grenade_stock"))
        if not item:
            return
        self.highlight(target)
        stage.picture("none-left")
        stage.press("y", 145)
        stage.pause(1)
        stays, held = stage.ask("gun", "equipment").get("open"), self.held()
        self.close()
        stage.note(empty_choice=dict(stays=stays, held=held))
        stage.expect(stays and not held, f"the one with none left does not come into the hand, and the wheel stays open: {stays} {held}")

    def ready(self, target, state):
        gun = self.held()
        return gun.get("kind") == "grenade" and gun.get("id") == target["model"] and gun.get("state") == state

    def stow(self):
        self.close()
        if self.held():
            self.stage.until("the grenade no longer aimed before stowing", lambda: (self.held().get("state") or 0) in (0, 2), 5)
            if self.held():
                self.stage.press("y", 180)
                self.stage.until("the hands empty after native stow", lambda: not self.held(), 5)


def launch_once(stage, wheel, target):
    observed = wheel.observation(target, "prelaunch")
    before = observed["native"]
    stock = wheel.total(observed["active"], "active before launch")
    if not observed["active"]["loaded"]:
        stage.unknown("the selected grenade has no loaded unit for the native trigger proof")
    stage.hands(right=(.19, 1.41, -.36, 0, 90, 0))
    stage.sim("trigger r 0", "trigger l 1")
    stage.until("the native grenade aiming state", lambda: wheel.ready(target, 4), 5)
    stage.pause(.20)
    wheel.quiet(observed, {"native": wheel.native()}, "aiming alone")
    samples, pressed = [], False

    def read(phase):
        sample = {"phase": phase, "pad": stage.ask("pad", "status"), "gun": wheel.held(),
                  "native": stage.ask("arms", "grenade")}
        samples.append(sample)
        stage.note(grenade_trigger_trace=samples)
        return sample

    neutral = read("aimed")
    stage.sim("trigger r 1")
    try:
        stage.pause(.10)
        down = read("pressed")["pad"]
        pressed = (down.get("connected") is True and down.get("xr") is True and down.get("fresh") is True
                   and down.get("polls", 0) > neutral["pad"].get("polls", 0)
                   and down.get("lt", 0) > 30 and down.get("rt", 0) > 30
                   and neutral["pad"].get("rt", 255) <= 16)
        stage.pause(.08)
    finally:
        stage.sim("trigger r 0")
    end = stage.clock() + 4
    sample = read("released")
    while sample["native"].get("created", 0) <= before["created"] and stage.clock() < end:
        stage.pause(.18)
        sample = read("waiting")
    if sample["native"].get("created", 0) > before["created"]:
        stage.pause(.65)
        sample = read("settled")
    after = sample["native"]
    shot = after.get("last") or {}
    observed_after = stage.ask("arms", "equipment")
    target_after = wheel.item(observed_after, target) if observed_after.get("ok") else None
    stage.note(grenade_after=after, grenade_slot_after=observed_after.get("selected"),
               grenade_item_after=target_after)
    window = samples[:3]
    aimed_tick, released_tick = (row["pad"].get("last_poll") for row in (window[0], window[-1]))
    native_intent = False
    if (type(aimed_tick) is int and type(released_tick) is int and aimed_tick < released_tick
            and neutral["pad"].get("rt", 255) <= 16 and neutral["pad"].get("lt", 0) > 30):
        for row in samples[1:]:
            fire = row["native"]
            tick = fire.get("fire_tick")
            if (fire.get("fire_probe") is True and fire.get("fire_model") == target["model"]
                    and type(tick) is int and aimed_tick < tick <= released_tick
                    and fire.get("fire_count", 0) > neutral["native"].get("fire_count", 0)):
                native_intent = True
                break
    stage.note(grenade_fire_evidence={"xr_pad_press": pressed, "native_fire_input": native_intent,
                                     "window": [aimed_tick, released_tick]})
    if not (pressed or native_intent):
        stage.unknown("the attempted launch has no fresh native right-trigger poll or fire input")
    if after.get("ok") is not True:
        stage.unknown("the native grenade probe lost its player before confirming the launch")
    stage.expect(sample["pad"].get("rt", 255) <= 16, "the right trigger returns to neutral")
    stage.expect(after["created"] > before["created"], "one matching throwable created after the original trigger")
    stage.expect(after.get("armed_requests", 0) - before.get("armed_requests", 0) <= 1,
                 "one trigger does not submit multiple armed native throw requests")
    stage.expect(after["created"] == before["created"] + 1 and after["calls"] == before["calls"] + 1
                 and shot.get("model") == target["model"], "one native creation reached the selected grenade, with no duplicate")
    stage.expect(all(len(shot.get(key, [])) == 3 and all(math.isfinite(x) for x in shot[key]) for key in ("start", "velocity"))
                 and math.hypot(*shot["velocity"]) > .10, "the native creator received a finite position and a nonzero launch velocity")
    remaining = wheel.stock(target, exhausted=stock == 1)
    stage.note(grenade_stock_before=stock, grenade_stock_after=remaining)
    stage.expect(remaining == stock - 1, "one native launch consumed exactly one unit of grenade stock")
