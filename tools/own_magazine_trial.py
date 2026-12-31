"""The hands reload a long gun with its own magazine: one falls, one goes in, the bolt is pulled, and every round is counted."""

import re
from contextlib import ExitStack

from ammo_trial import AmmoTrial
from given_gun import TRADE, drawn, last_trade, put_back, wheel_of
from perf_measure import fit
from stage import AimedShots, Broken, Failed

HANDS = {"left": (-0.24, 1.02, -0.1, 0, 0, 0), "right": (0.1, 1.5, -0.42, 0, 90, 0)}
SYSTEM_ALONE = [19]  # the System page without the terminal under it: B closes it, the menu button does not
HIP, UNDER_THE_GUN = (-0.24, 1.02, -0.1), (0.04, 1.34, -0.42)
BOLT, BOLT_BACK = (0.04, 1.5, -0.55), (0.04, 1.5, -0.41)  # beside the receiver, the barrel ahead


def manual_reload(stage, cleanup, physical):
    """Use manual reloads in the selected mode and restore every previous switch on exit."""
    kept = stage.ask("panel")["fit"]
    stage.note(physical=physical)
    for key, value in (("auto_reload", 0), ("magazine_on_b", 0), ("physical_reload", int(physical))):
        if kept[key] != value:
            cleanup.callback(fit, stage, key, kept[key])
            fit(stage, key, value)


def prove_models(stage, models, *, physical=False):
    """Trade one long gun on a private copy, then restore the whole scene even if the trade back succeeds."""
    models = tuple(models)
    digest = stage.context.get("scene_sha256")
    if stage.context.get("scene") != "slope-2" or not isinstance(digest, str) or not re.fullmatch("[a-fA-F0-9]{64}", digest):
        stage.broken("the model trial requires a named slope-2 copy with a scene digest")
    if not models or any(type(m) is not int or not 1 <= m <= 65535 for m in models) or len(set(models)) != len(models):
        stage.broken("choose distinct nonzero weapon IDs")
    wheel, verified, stocks = wheel_of(stage), [], []
    stage.note(requested_models=models, verified_models=verified, model_stock=stocks)

    def arm(model):
        if stage.ask("set", "gun.reload_trial", str(model)).get("ok") is not True:
            if not model:  # Retry a refused disarm before returning the gun, but still fail the trial.
                stage.ask("set", "gun.reload_trial", "0")
            stage.broken(f"could not set gun.reload_trial to {model}")

    with ExitStack() as cleanup:
        manual_reload(stage, cleanup, physical)
        cleanup.callback(stage.sim, "input clear")
        cleanup.callback(stage.head)
        cleanup.callback(put_back, stage)
        cleanup.callback(arm, 0)
        # The first trade refuses any gun already carried. Each later trade replaces that exact slot.
        traded_slot = None
        for model in models:
            arm(model)
            stage.expect(drawn(stage, wheel, model, slot=traded_slot), f"{model}: newly created gun offered on the wheel")
            line = last_trade(stage)
            trade = TRADE.search(line)
            stage.expect(line != stage.context["trades"][-1] and trade and trade[1] == str(model)
                         and trade[2] == "is carried now" and int(trade[3]) > 0
                         and (not verified or int(trade[3]) == verified[-1]), f"{model}: the game made a new gun")
            kind = "pistol" if 39 <= model <= 42 else "long"
            slot = wheel.current()
            stage.expect(slot and slot.get("model") == model and slot.get("kind") == kind, f"{model}: selected as {kind}")
            index = slot.get("slot")
            stage.expect(type(index) is int and index > 0 and traded_slot in (None, index), f"{model}: the traded slot is selected")
            traded_slot = index
            stage.hands(**HANDS)
            stage.pause(.55)
            mag, ammo = stage.ask("gun", "magazine"), stage.ask("gun", "ammo")
            stocks.append({"model": model, "kind": kind, "slot": index, "ammo": ammo, "magazine": mag.get("available")})
            stage.expect(mag.get("available") is True and mag.get("place") == "in" and not mag.get("drum"),
                         f"{model}: own removable magazine attached")
            capacity, loaded, reserve = (ammo.get(key) for key in ("capacity", "loaded", "reserve"))
            if any(type(ammo.get(key)) is not int or ammo[key] <= 0 for key in ("instance", "feed")):
                stage.unknown(f"{model}: missing instance or ammunition feed")
            if (ammo.get("available") is not True or ammo.get("model") != model or ammo.get("consumes_rounds") is not True
                    or ammo.get("consumes_reserve") is not True or any(type(n) is not int for n in (capacity, loaded, reserve))
                    or not 1 < capacity <= 1000 or loaded != capacity or reserve != 3):
                stage.unknown(f"{model}: expected a full magazine and three finite spare rounds, got {loaded}/{capacity}, reserve {reserve}")
            failure = prove(stage, model, kind, initial={**ammo, "slot": index}, physical=physical)
            stage.expect(not failure, failure or f"{model}: fired again after B and dry reloads")
            verified.append(model)


def prove(stage, model, kind="long", *, initial=None, physical=False):
    """Both reloads of the gun in the hand. Returns what failed, so that one gun does not hide the next."""
    failed = None
    stage.head(pitch=-38)
    try:
        proof = OwnMagazine(stage, str(model), kind, physical=physical)
        stage.expect(proof.gun.weapon == model, f"{model}: the requested gun is still in hand on aim")
        stage.note(**{f"ammo_{model}": proof.ammo.evidence})
        if initial is not None:
            aimed = proof.ammo.ready()
            slot = stage.ask("gun", "slot")
            stage.expect(slot.get("available") is True and slot.get("state") == 4 and slot.get("model") == model
                         and slot.get("slot") == initial["slot"], f"{model}: the traded slot is still held on aim")
            stage.expect(all(aimed.get(key) == initial.get(key) for key in ("instance", "feed", "capacity", "loaded", "reserve", "shots")),
                         f"{model}: the same instance, feed and ammunition on aim")
        proof.by_button(f"m{model}")
        proof.by_running_dry(f"m{model}")
    except Failed as why:
        failed = f"{model}: {why}"
    stage.sim("input clear")
    stage.head()
    stage.hands(**HANDS)
    return failed


def interrupt(stage, selection, choice, at):
    """A lost hand, another gun, an empty holster and the menu, each in the middle of a reload. No round and no gun gets lost.
    `at` takes one line before each step, so that a game that ends names its place. The menu comes first. With the aim's trigger
    held the game shows its System page alone, and the reload waits behind it. The terminal's map makes the game clear the loose
    magazines away, so the gun is whole again after it."""
    proof = OwnMagazine(stage, str(choice["model"]))
    at("one shot")
    proof.ammo.fire("before")

    def rounds():
        row = proof.read()
        return row["loaded"], row["reserve"]

    kept = rounds()

    def out(why):
        at(f"the magazine falls: {why}")
        stage.sim("btn b press 150")
        proof.wait("out", 1.5)
        stage.pause(1)  # it reaches the ground

    def same(place, why):
        row = proof.wait(place, 3)
        stage.expect((row["loaded"], row["reserve"]) == kept, f"{why}: every round is still there")
        stage.expect(place != "in" or row["pieces"] == [None, None], f"{why}: no loose magazine stays behind")

    def menu(why, place):
        def state():
            return stage.ask("vr", "status")["state"]

        def seen(when):
            row, gun = stage.ask("gun", "magazine"), stage.ask("gun", "slot")
            at(f"{when}: {row.get('place')}, {row.get('loaded')} loaded, {sum(map(bool, row.get('pieces') or []))} loose, "
               f"gun {gun.get('model')} in state {gun.get('state')}")

        at(f"the menu opens: {why}")
        stage.game_menu()
        stage.until("the menu as a screen", lambda: state() == "screen", 10)
        seen("the menu is there")
        stage.pause(1.5)
        seen("the menu waits")
        alone = stage.ask("menu").get("pages") == SYSTEM_ALONE
        for last in (False, True):
            pages = stage.ask("menu").get("pages")
            button = "b" if last and pages == SYSTEM_ALONE else "menu"  # System without the map: B is known to close it
            at(f"pages {pages}, {button} to close them: {why}")
            stage.press(button)
            try:
                stage.until("both eyes back after the menu", lambda: state() == stage.ready, 10)
                break
            except Failed as stuck:
                if last:
                    raise Failed(f"{why}: {stuck}") from None
        seen("both eyes are back")
        stage.hands(**HANDS)
        stage.pause(.5)
        same(place if alone else "in", f"after a menu, {why}")
        return alone

    menu("no reload, the trigger held", "in")
    out("menu with the trigger held")
    if not menu("the magazine out, the trigger held", "out"):
        out("menu with the trigger open")
    stage.sim("trigger l 0")
    stage.pause(.5)
    if not menu("the magazine out, the trigger open", "out"):
        stage.picture("after-the-map", full=True)
        out("menu with a fresh one in the hand")
    proof.lift()
    if not menu("a fresh one in the hand, the trigger open", "hand"):
        out("a hand out of sight")
    proof.lift()
    at("the hand out of sight for a moment")
    stage.sim("hand l valid off")
    stage.pause(.2)
    stage.sim("hand l valid on")
    same("hand", "a hand out of sight for a moment")
    at("the hand out of sight for long")
    stage.sim("hand l valid off")
    stage.pause(2)
    same("out", "a hand out of sight for long")
    stage.sim("hand l valid on", "input clear")  # the wheel is read with the gun down
    stage.hands(**HANDS)
    stage.pause(.3)

    def turn_to_it(now):
        while now and now["slot"] != choice["slot"]:
            at(f"the next gun after {now['model']}")
            now = selection.cycle(now)
        stage.expect(now is not None, "and the first one again")
        stage.until("the gun's own magazine to be known again", lambda: stage.ask("gun", "magazine").get("available") is True, 3)
        at("its magazine is known")

    at("another gun")
    other = selection.cycle(choice)
    stage.expect(other is not None, "another gun in the middle of a reload")
    turn_to_it(other)
    same("in", "after another gun")

    out("put away")
    at("the gun goes away")
    away = stage.weapon(False)
    at("and a gun is drawn again")
    if not away or not stage.weapon(True):
        stage.unknown("the game did not put the gun away and draw one again")
    stage.hands(**HANDS)
    turn_to_it(stage.until("the drawn gun ready", selection.current, 5))  # the game may draw another one
    same("in", "after the holster")

    at("a whole reload after all of it")
    proof = OwnMagazine(stage, f"{choice['model']}_after")
    before = proof.read()["steps"]
    out("the last one")
    proof.reload("after_all", before=before, start=proof.ammo.ready())
    at("done")


def vr_off_in_the_page(stage, selection, choice, at, out):
    """The clean-up of the run that ended at 05:16 on 22/12: System alone stays open, VR goes off, the D-pad is pressed, VR comes on."""
    why = "a magazine out" if out else "no reload"
    proof = OwnMagazine(stage, f"{choice['model']}_{'out' if out else 'in'}")
    at(f"one shot: {why}")
    proof.ammo.fire("out" if out else "in")
    if out:
        at("the magazine falls")
        stage.sim("btn b press 150")
        proof.wait("out", 1.5)
        stage.pause(1)

    def pages():
        return stage.ask("menu").get("pages")

    at(f"the menu opens, the trigger held: {why}")
    stage.game_menu()
    stage.until("the menu as a screen", lambda: stage.ask("vr", "status")["state"] == "screen", 10)
    stage.pause(1.5)
    if pages() != SYSTEM_ALONE:
        stage.unknown(f"the game opened {pages()}, not System alone")
    at("the menu button again")
    stage.press("menu")
    stage.pause(15)
    at(f"pages {pages()}; every control let go")
    stage.sim("input clear", "hand l valid on")
    selection.current()  # four seconds that press nothing
    ask = stage.ask

    def told(*words, **more):
        if words not in (("vr", "status"), ("arms",), ("viewpoint", "status")):
            at(f"asks: {' '.join(words)}")
        return ask(*words, **more)

    stage.ask = told
    try:
        stage.weapon(False)
    except (Broken, Failed) as late:  # both eyes cannot come back into a menu
        at(f"the weapon's word: {late}")
    finally:
        stage.ask = ask
    for second in range(15):
        at(f"alive, {second} s after it, pages {pages()}")
        stage.pause(1)
    stage.picture(f"page-{'out' if out else 'in'}")
    if pages() == SYSTEM_ALONE:
        at("b to close the page")
        stage.press("b")
    stage.until("both eyes back", lambda: stage.ask("vr", "status")["state"] == stage.ready, 10)
    at(f"both eyes back: {why}")


class OwnMagazine:
    def __init__(self, stage, name, kind="long", *, physical=False):
        self.stage, self.name = stage, name
        self.physical = physical
        self.bolted = kind == "long"  # a pistol is ready as soon as its magazine is in
        self.drawn = False  # True for a revolver: it has a drum and no magazine of the game's
        self.rows = []
        stage.note(**{f"magazine_{name}": self.rows})
        gun = AimedShots(stage, draw=False, **HANDS)
        self.ammo = AmmoTrial(stage, gun, kinds=(kind,))
        # Some pistols repeat too. End single-shot pulls in the runtime, independent of pipe latency.
        self.ammo.pulse_ms = 50
        self.gun = gun

    def read(self):
        reply = self.stage.ask("gun", "magazine")
        if reply.get("available") is not True or not isinstance(reply.get("pieces"), list):
            self.stage.unknown(f"the gun lost its own magazine: {reply}")
        self.drawn = reply.get("drum") is True
        key = ("place", "loaded", "reserve", "steps")
        if not self.rows or any(self.rows[-1][k] != reply[k] for k in key):
            self.rows.append(reply)
        return reply

    def wait(self, place, seconds):
        self.stage.until(f"the magazine to be {place}", lambda: self.read()["place"] == place, seconds)
        return self.read()

    def quiet(self, start, seconds, what):
        """Watch the count and the gun while nothing may fire, refill or play the game's own reload."""
        end = self.stage.clock() + seconds
        while self.stage.clock() < end:
            row = self.ammo.sample()
            if row:
                self.stage.expect(row["state"] != 8, f"{what}: the game plays no reload of its own")
                self.stage.expect((row["shots"], row["loaded"], row["reserve"]) == (start["shots"], start["loaded"], start["reserve"]),
                                  f"{what}: no shot, no refill and no round lost")
            self.stage.pause(.05)

    def pull(self, start, what):
        self.stage.sim("trigger r 1")
        try:
            self.quiet(start, .5, what)
        finally:
            self.stage.sim("trigger r 0")

    def felt(self):
        applied = (self.stage.state().get("hapticR") or {}).get("applied")
        if type(applied) is not int:
            self.stage.unknown("the right hand does not report haptics")
        return applied

    def fall(self):
        """The empty one goes down and the fresh one stays out of sight."""
        if self.drawn:
            return
        path, end = [], self.stage.clock() + .9
        while self.stage.clock() < end:
            empty, fresh = self.read()["pieces"]
            if empty:
                path.append([round(empty[axis], 3) for axis in ("x", "y", "z")])
            self.stage.expect(not fresh or not fresh["visible"], "the fresh magazine waits out of sight")
            self.stage.pause(.03)
        self.stage.note(**{f"fall_{self.name}_{len(self.rows)}": path})
        self.stage.expect(len(path) > 3 and path[0][2] - path[-1][2] > .3, "the empty magazine falls to the ground")

    def move(self, start, end, steps, first=0, last=None, *, pitch=0):
        for i in range(first + 1, (steps if last is None else last) + 1):
            at = [a + (b - a) * i / steps for a, b in zip(start, end)]
            self.stage.sim_sample("hand l grip pose {:.4f} {:.4f} {:.4f} 0 {} 0".format(*at, pitch))

    def lift(self):
        """The left hand takes the fresh one at the hip and brings it half way. Returns the game's own piece in the hand."""
        stage = self.stage
        stage.sim("grip l 0", "hand l grip pose {} {} {} 0 0 0".format(*HIP))
        stage.pause(.25)
        stage.sim("grip l 1")
        stage.pause(.2)
        self.move(HIP, UNDER_THE_GUN, 12, last=7)
        held = self.wait("hand", 1)["pieces"][1]
        if self.drawn:
            return None
        stage.expect(held and held["visible"], "the game shows its own magazine in the hand")
        return held

    def seat(self, picture=None):
        stage, held = self.stage, self.lift()
        if picture:
            stage.picture(picture, full=True)
        self.move(HIP, UNDER_THE_GUN, 12, first=7)
        stage.sim("hand l grip pose {} {} {} 0 0 0".format(*UNDER_THE_GUN))
        moved = self.read()["pieces"][1]
        stage.expect(self.drawn or moved and max(abs(moved[a] - held[a]) for a in ("x", "y", "z")) > .05, "and it follows the hand")
        stage.pause(.1)
        stage.sim("grip l 0")
        return self.wait("bolt" if self.bolted else "in", 1.5)

    def insert(self, name, picture):
        """Move a tracked left grip up the guide and measure the loose part against the socket before release."""
        stage, held = self.stage, self.lift()
        if not held or stage.ask("panel")["fit"].get("physical_reload") != 1:
            stage.unknown("the physical gesture needs a visible magazine and the physical reload setting")
        # The right grip in HANDS has pitch 90. Follow the well in those axes for the final 14 cm.
        start = tuple(a + (b - a) * 7 / 12 for a, b in zip(HIP, UNDER_THE_GUN))
        end = (.074, 1.378, -.514) if self.bolted else (.087, 1.382, -.412)
        if self.gun.weapon in (*range(28, 36), 147, 148, 155, 156, 225):
            end = (.074, 1.378, -.274)  # the shotgun guide is 24 cm farther back
        low = (end[0], end[1] - .14, end[2])
        self.move(start, low, 9, pitch=90)
        stage.pause(.15)
        self.move(low, end, 14, last=10, pitch=90)
        stage.pause(.32)  # let two settled updates measure the part still in the guide
        self.move(low, end, 14, first=10, pitch=90)
        stage.pause(.36)
        seen = self.wait("hand", .5)
        contact = {key: seen.get(key) for key in ("mount_captured", "mount_error_mm", "mount_rotation_cos", "loaded", "reserve",
                                                 "mount_right_mm", "mount_forward_mm", "mount_up_mm")}
        stage.note(**{f"contact_{self.name}_{name}": contact})
        error, turn = contact["mount_error_mm"], contact["mount_rotation_cos"]
        if contact["mount_captured"] is not True or type(error) not in (float, int) or type(turn) not in (float, int):
            stage.unknown("the actual magazine socket was not measured")
        piece = seen["pieces"][1]
        stage.expect(piece and piece["visible"] and max(abs(piece[a] - held[a]) for a in ("x", "y", "z")) > .05,
                     "the game's magazine stays visible and moves with the hand")
        stage.expect(0 <= error <= 5 and .995 <= turn <= 1.00001, "the magazine meets the well within 5 mm and 6 degrees")
        if picture:
            stage.picture(picture, full=True)
        stage.sim("grip l 0")
        seated = self.wait("bolt" if self.bolted else "in", 2)
        if not self.bolted:
            self.move(end, HIP, 10, pitch=90)
            stage.pause(.25)
        return seated

    def bolt(self):
        stage = self.stage
        stage.sim("hand l grip pose {} {} {} 0 0 0".format(*BOLT))
        stage.pause(.15)
        stage.sim("grip l 1")
        stage.pause(.12)
        self.move(BOLT, BOLT_BACK, 7)
        stage.pause(.08)
        stage.sim("grip l 0")
        return self.wait("in", 1)

    def reload(self, name, *, before, start, picture=None):
        """From a magazine that is out of the gun to the next shot. `before` holds the steps counted before it fell."""
        stage, total = self.stage, start["loaded"] + start["reserve"]
        self.pull(start, f"{name}: the magazine out")
        loaded = self.insert(name, picture) if self.physical else self.seat(picture)
        full = min(start["capacity"], total)
        # The mod counts before the update in which it loads the gun, so for one game frame the seat shows the old count.
        end = stage.clock() + .5
        while (loaded["loaded"], loaded["reserve"]) != (full, total - full) and stage.clock() < end:
            stage.pause(.02)
            loaded = self.read()
        stage.expect((loaded["loaded"], loaded["reserve"]) == (full, total - full), f"{name}: the game loaded the gun from its reserve")
        seated = {**start, "loaded": full, "reserve": total - full}
        once = ["drop", "seat"] + ["loosen"] * (not self.drawn)
        after = loaded["steps"]
        if self.bolted:
            felt = self.felt()
            self.pull(seated, f"{name}: the bolt open")
            stage.expect(self.felt() >= felt + 2, f"{name}: a trigger pulled on the open bolt gives two taps")
            after = self.bolt()["steps"]
            once += ["click", "slide", "rack"]
        if start["state"] == 2:
            # A scoped gun stays down until the bolt has been worked, even with rounds in the magazine.
            stage.sim("trigger l 1")
            self.gun.wait(4, "back on aim with the new magazine", 4, shots=start["shots"])
        steps = {key: after[key] - before[key] for key in after}
        stage.note(**{f"steps_{self.name}_{name}": steps})
        stage.expect(all(steps[key] == (key in once) for key in steps if key not in ("take", "back")),
                     f"{name}: each step once, and no more than this gun has")
        self.quiet(seated, .5, f"{name}: the gun whole again")
        self.ammo.fire(name)

    def by_button(self, picture):
        self.ammo.fire("before_button")
        start, before = self.ammo.ready(), self.read()["steps"]
        self.stage.sim("btn b press 150")
        self.wait("out", 1)
        self.fall()
        self.stage.picture(f"{picture}-out", full=True)
        self.stage.sim("btn b press 150")  # a second press lets nothing more fall
        self.reload("button", before=before, start=start, picture=f"{picture}-hand")

    def by_running_dry(self, picture, seconds=32):
        """Hold the trigger until the last round has left. The empty one falls with no other input."""
        stage, start, before = self.stage, self.ammo.ready(), self.read()["steps"]
        stage.context["restore_private_scene"] = True
        end, last, since = stage.clock() + seconds, start["shots"], stage.clock()
        stage.sim("trigger r 1")
        try:
            while True:
                row = self.ammo.sample()
                if row and not row["loaded"]:
                    break
                if row and row["shots"] != last:
                    last, since = row["shots"], stage.clock()
                elif stage.clock() - since > .7:  # a gun that fires once for each pull
                    stage.sim("trigger r 0")
                    stage.sim("trigger r 1")
                    since = stage.clock()
                if stage.clock() >= end:
                    stage.unknown("the gun did not run dry in time")
                stage.pause(.03)
            self.wait("out", 1.5)
            self.fall()
        finally:
            stage.sim("trigger r 0")
        stage.picture(f"{picture}-dry", full=True)
        # BodyFeed drops the scope on the last round even with the aim trigger held.
        scoped = self.gun.weapon in (24, 26, 27)
        dry = self.ammo.ready(empty_scope=scoped)
        if scoped:
            stage.sim("trigger l 0")
            stage.note(**{f"lowered_{self.name}": dry})
        stage.expect(dry["shots"] - start["shots"] == start["loaded"] and dry["reserve"] == start["reserve"],
                     "every round of the magazine was a shot and none came from the reserve")
        stage.sim("btn b press 150")
        self.quiet(dry, 1, "dry")
        self.reload("dry", before=before, start=dry)
