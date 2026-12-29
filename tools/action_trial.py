"""The wheel's Actions: what is chosen, and what the mod and the game do then."""
import json
import math
import re
import shutil

import scope_match
from scope_picture import is_scope, light_of, measure
from stage import lens_of, rise_of
from wheel_trial import LOOK, WRIST, Pointing, on_wheel

LOOK_FAR, PHOTO, CALL = 201, 202, 203  # the slots of core::SlotOf(WheelAction)
BACK = 0x20  # the pad's View button


class Actions:
    def __init__(self, stage):
        self.stage, self.wheel, self.seen = stage, Pointing(stage), {}
        stage.note(actions=self.seen)
        if self.wheel.held():
            stage.broken("start on foot with empty hands")

    def frames(self):
        return self.stage.ask("vr", "status").get("scope_frames", 0)

    def photos(self):
        return sorted((self.stage.sim_folder / "profile" / "Pictures" / "Death Stranding 2 VR").glob("*.png"))

    def open(self):
        """The wheel at its Actions, by A from the weapons, and the way there."""
        stage, page = self.stage, self.wheel.open()
        way = [page["tab"]]
        while page["tab"] != "actions" and len(way) < 5:
            stage.press("a", 120)
            page = self.next_tab(way)
            way.append(page["tab"])
        self.seen["way"] = way
        stage.expect(way in (["weapons", "tools", "actions"], ["weapons", "tools", "projects", "actions"]), f"A goes by the tools to the actions: {way}")
        return page

    def faces(self):
        """Which way the body faces, in degrees to the left."""
        frame = self.stage.ask("path", str(self.stage.ask("path")["count"] - 1))["frames"][-1]
        return math.degrees(math.atan2(-frame[23], frame[24]))

    def straight(self):
        """The Actions by one push of the right stick to the right, which turns nobody."""
        stage = self.stage
        stage.ask("path", "start")
        stage.hands(left=WRIST)
        stage.head(**LOOK)  # the body goes along with that look, by 27 degrees, before the push
        stage.pause(1)
        before = self.faces()
        page = self.wheel.open(way=(1, 0))
        stage.pause(.3)
        turned = math.remainder(self.faces() - before, 360)
        self.seen["straight"] = {"tab": page["tab"], "turned": round(turned, 1)}
        stage.expect(page["tab"] == "actions", f"the right stick to the right opens the actions: {page['tab']}")
        stage.expect(abs(turned) < 3, f"and turns nobody: {self.seen['straight']}")
        return page

    def next_tab(self, way):
        """The tab after A. The game reads its items first, which takes it longer in a slow moment: an open wheel without items is no shut one."""
        stage, since = self.stage, self.stage.clock()
        while True:
            stage.pause(.05)
            answer = stage.ask("gun", "equipment")
            waited = round(stage.clock() - since, 2)
            if not answer.get("open"):
                stage.expect(False, f"A shut the wheel after {way}, {waited} s later: {answer}")
            if answer.get("models") and answer["tab"] != way[-1]:
                self.seen.setdefault("read in", []).append(waited)
                stage.pause(max(.3, .4 - waited))  # until the button is up and the tab is drawn
                return self.wheel.page() or stage.expect(False, f"the wheel shut by itself on {answer['tab']}")
            stage.expect(waited < 2, f"A turns to the next tab after {way}: {answer}")

    def choose(self, slot, watch=0):
        """Points at that tile and closes the hand. The buttons of the game's pad for `watch` seconds from then on."""
        page = self.open()
        if slot not in page["slots"]:
            self.wheel.leave()
            return self.stage.expect(False, f"the actions have a tile {slot}: {page['slots']}")
        self.wheel.aim(on_wheel(page["slots"].index(slot), len(page["slots"])))
        self.stage.pause(.2)
        self.stage.sim("grip r 1")
        pressed, end = [], self.stage.clock() + max(watch, .35)
        while self.stage.clock() < end:
            pressed.append(self.stage.ask("pad", "status").get("buttons", 0))
            self.stage.pause(.02)
        self.stage.sim("grip r 0")
        self.wheel.leave()
        self.stage.expect(not self.wheel.page() and not self.wheel.held(), "the choice shuts the wheel and brings nothing into the hand")
        return pressed

    def shows_far(self, name):
        """The circle is open: more frames of it, and the round picture in both eyes."""
        before = self.frames()
        self.stage.pause(1)
        self.seen[name] = {"frames": self.frames() - before, "picture": measure(self.stage, name)}
        self.stage.expect(self.seen[name]["frames"] > 30 and is_scope(self.seen[name]["picture"]), f"{name}: one round picture, black around it, in both eyes")

    def eye(self, name, record, side=0):
        """One eye's picture from the evidence, to be read at tangents."""
        path = self.stage.folder / f"{name}_{('left', 'right')[side]}.png"
        return scope_match.Picture(*light_of(path, lens_of(record)[2 * side:2 * side + 2], rise_of(record)))

    def take(self, name):
        return self.eye(name, self.stage.picture(name, full=True))

    def enlarges(self, name, plain):
        """The circle shows the middle of the view, four times as large. `plain` was taken the same way without it."""
        circle = self.take(name)
        found = self.seen[name] = scope_match.match(circle, plain)
        wrong = scope_match.verdict(found)
        if wrong is None:
            self.stage.unknown(f"{name}: too little in the middle of the view to measure by: {found}")
        self.stage.expect(not wrong, f"{name}: four times as large, about the middle of the view. {wrong or found}")

    def turns(self, name, plain, pitch, frames=24, speed=8):
        """The circle in consecutive frames of the headset while the head turns: the mod's own between two pairs of the game among them."""
        stage = self.stage
        stage.sim(f"head pose 0 1.7 0 5 {pitch} 0", f"head orbit {-speed} 9000")
        stage.pause(.4)
        first = stage.ask("vr", "status")
        stage.burst(frames)
        stage.pause(.1)
        last = stage.ask("vr", "status")
        records = sorted(((int(re.search(r"_f([0-9]+)", path.name)[1]), path) for path in stage.folder.glob("rest_f*.json")))
        eyes, ways = [[], []], []
        for number, path in records:
            record = json.loads(path.read_text(encoding="utf-8"))
            ways.append(-math.tan(math.radians(record["head"]["ypr"][0])))
            for side in (0, 1):
                eyes[side].append(self.eye(path.stem, record, side))
        drawn, made, plain_ones, pairs = (last.get(key, 0) - first.get(key, 0) for key in ("frames", "own_made", "own_plain", "pairs"))
        rounds = [scope_match.round_one(eyes[side][i]) for i in range(len(records)) for side in (0, 1)]
        along, numbers = scope_match.goes_along(eyes[0], plain), [number for number, _ in records]
        parts = scope_match.stretches(ways, numbers)
        self.seen[name] = {"frames": len(records), "judged": [[part.start, part.stop - 1] for part in parts],
                           "own frames": f"about {round(len(records) * made / max(1, drawn))} of these" if made else "none was made while the circle was open: this says nothing about them",
                           "meanwhile": {"drawn": drawn, "made": made, "plain": plain_ones, "pairs": pairs},
                           "head": [round(way, 4) for way in ways], "land": along, "circle": rounds}
        wrong = scope_match.turn_verdict(rounds, along, ways, numbers)
        if wrong is None:
            stage.unknown(f"{name}: the head did not turn evenly for six frames in a row: {ways}")
        stage.expect(not wrong, f"{name}: the circle stands and the land goes along with the head. {wrong}")

    def is_shut(self, name):
        self.stage.pause(.5)
        before = self.frames()
        self.stage.pause(.5)
        self.stage.expect(self.frames() == before, f"{name}: the circle shuts and stays shut")

    def new_photo(self, name, before, plain=None):
        """`plain`: the eye's picture the same way, to compare a photo of all that it sees with."""
        self.stage.until(f"{name}: a photo in Pictures", lambda: len(self.photos()) > len(before), 6)
        self.stage.pause(1)
        file = next(path for path in self.photos() if path not in before)
        shutil.copy2(file, self.stage.folder / f"{name}.png")  # the profile goes with the run
        self.seen[name] = told = look_at(file)
        self.stage.expect(max(told["black"]) < 3, f"{name}: no black border: {told}")
        self.stage.expect(abs(told["shape"] - 4 / 3) < .005 and told["wide"] > 200, f"{name}: four by three and of some size: {told}")
        self.stage.expect(told["light"] > 8 and told["varies"] > 4, f"{name}: it shows the world: {told}")
        if plain:
            told["fits"] = scope_match.photo_fits(grey(file), *plain[1:], plain[0])
            self.stage.expect(told["fits"] > .6, f"{name}: each thing lies where the eye saw it: {told}")

    def rest(self):
        self.stage.sim("input clear")
        self.stage.head()
        self.stage.hands()


def grey(file):
    import numpy as np
    from PIL import Image
    with Image.open(file) as picture:
        return np.asarray(picture.convert("L"), dtype=float)


def look_at(file):
    light = grey(file)
    return {"black": scope_match.black_edges(light), "name": file.name, "wide": light.shape[1], "shape": round(light.shape[1] / light.shape[0], 3),
            "light": round(float(light.mean()), 1), "varies": round(float(light.std()), 1)}
