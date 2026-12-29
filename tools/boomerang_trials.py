"""The boomerang out of the wheel, and what the game and the mod say of it while it flies."""
from grenade_trials import GrenadeWheel

MODELS = 138, 139
LATE = 2.5  # seconds: a throw makes its weapon in the first half second
LONGEST = 12  # seconds to wait for it. The mod itself gives the hand back after 10


class BoomerangWheel(GrenadeWheel):
    def candidate(self):
        catalog = self.catalog()
        if catalog["selected"] or self.held():
            self.stage.broken("start on foot with empty hands")
        offers = {row["slot"] for row in catalog["rows"] if row["mapped"] and row["equip_offered"]}
        for item in catalog["items"]:
            if item["model"] in MODELS and item["slot"] in offers:
                return item
        self.stage.unknown("no boomerang is offered to his hand in this scene")

    def ready(self, target, state):
        gun = self.held()
        return gun.get("kind") == "boomerang" and gun.get("id") == target["model"] and gun.get("state") == state

    def flight(self):
        return self.native().get("boomerang") or {}


def switched(stage, on):
    if stage.ask("set", "boomerang.hand", str(int(on))).get("ok") is not True:
        stage.broken("the mod has no live switch boomerang.hand")


def stroke(before, after, gap):
    """How far one stroke of the arm came: the states of the weapon since, and what the game's own throw was asked and gave."""
    since = before["states"][-1][0] if before.get("states") else 0
    keys = "requests", "armed_requests", "early", "hand_velocities", "created", "opened_limits", "unmatched"
    return dict(gap_ms=gap, opened=after.get("opened_tick") != before.get("opened_tick"), refused_aim=after.get("refused_aim"),
                states=[step for step in after.get("states") or [] if step[0] > since], **{key: after.get(key, 0) - before.get(key, 0) for key in keys})


def follow(stage, wheel, before, wait):
    """From the throw until the flags of the game say that it is back, or no longer than LONGEST: every change of what is in the hand
    and of where the mod says the weapon is, with its time. `wait` lets a tenth of a second go by."""
    seen, began = [], stage.clock()
    while stage.clock() - began < LONGEST:
        gun, native = wheel.held(), wheel.native()
        flight = native.get("boomerang") or {}
        said = dict(kind=gun.get("kind"), state=gun.get("state"), where=flight.get("where"), created=native["created"] - before["created"])
        if not seen or {key: seen[-1][key] for key in said} != said:
            seen.append(dict(s=round(stage.clock() - began, 2), **said))
        if flight.get("returns", 0) > before["boomerang"]["returns"] and said["where"] == "hand":
            break
        if not said["created"] and stage.clock() - began > LATE:
            break  # a stroke that a stall of the bench broke off: nothing flies any more
        wait(.1)
    after = wheel.flight()
    row = dict(seen=seen, readable=after.get("readable"), **{key: after.get(key, 0) - before["boomerang"][key] for key in ("flights", "returns", "given_up")},
               last_ms=after.get("last_ms"), created=wheel.native()["created"] - before["created"])
    stage.note(flight=row)
    return row


def verdict(stage, row):
    """What the game did not answer is unknown. What the mod read wrongly is its fault."""
    if not row["created"]:
        stage.unknown(f"the game made no flying weapon: {row}")
    stage.expect(row["created"] == 1, f"one throw makes one flying weapon: {row}")
    stage.expect(row["readable"] and row["flights"] == 1, f"the mod reads that it flies: {row}")
    stage.expect(row["returns"] == 1 and not row["given_up"], f"and that it is back, before it gives the reading up: {row}")
