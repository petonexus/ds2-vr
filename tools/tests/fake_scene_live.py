"""The player's room whose way out ends in a scene of the game, with all that the mod and the game say while it plays."""
import tempfile
from pathlib import Path

import numpy
from PIL import Image

from fake_room import RoomPlayer
from fake_scene_pair import ASIDE, BEHIND, SCREEN, VIEWS, WIDTH


class FilmPlayer(RoomPlayer):
    """`flaw`: "around" starts all around, "flat" has one picture for both eyes, "level" two pictures without depth, "other" a body that
    the scene does not move, "silent" writes nothing of it, "repeats" takes the pause away at 0.9 s, "deaf" has no pause, "unsaid" one that
    only the picture shows, "holds" one that stays, "back" one by the back button too, "stiff" none by it, whatever the mod says, "faults" faults, "short" ends the scene at 6 s,
    "none" has no scene, "old" no command for it, "refused" a panel that does not take the way,
    "long" a scene that nothing ends, "longfault" one more with a fault of the mod in it."""
    loads = 45

    def __init__(self, flaw=""):
        super().__init__()
        self.flaw, self.scene, self.way = flaw, flaw != "none", 2 if flaw == "around" else 1
        self.fault, self.skips = "scene_stays" if flaw.startswith("long") else "", 0
        self.only_menu = True
        self.box = tempfile.TemporaryDirectory()
        self.stage.sim_folder = self.stage.folder = Path(self.box.name)
        self.stage.picture.side_effect = self.photograph
        self.paused_at, self.said, self.photographs, self.film_presses, self.broke = None, [], [], [], False

    def until(self, what, test, seconds):
        """The mod writes its log by itself, asked or not."""
        def test_and_say():
            if self.film():
                self.say()
            return test()
        return super().until(what, test_and_say, seconds)

    def film(self):
        if self.flaw == "short" and self.loaded_at and self.time > self.loaded_at + 6:
            self.scene = False
        return bool(self.scene and self.loaded_at and self.time >= self.loaded_at)

    def paused(self):
        if self.paused_at is not None and self.flaw == "repeats" and self.time > self.paused_at + .9:
            self.paused_at = None
        return self.film() and self.paused_at is not None and self.time > self.paused_at + .1

    def presses(self, button, ms=250):
        if self.film() and button == "menu":
            self.film_presses.append(ms)
            if self.flaw != "deaf" and (self.paused_at is None or self.flaw != "holds"):
                self.paused_at = self.time if self.paused_at is None else None
            return
        if self.film() and button == "b":
            if (not self.only_menu or self.flaw == "back") and self.flaw not in ("deaf", "stiff") and self.paused_at is None:
                self.paused_at = self.time
            return
        self.skips += self.film() and button == "a" and ms >= 2000
        super().presses(button, ms)

    def say(self):
        """The mod's log, a second into the scene."""
        if self.flaw == "silent" or self.time < self.loaded_at + 1:
            return
        seen = "on the screen" if self.way == 1 else "around him"
        line = f"{'not ' * (self.flaw == 'other')}moved by it, shown, head read, 0.9 m from the film's camera, seen {seen}"
        if self.said[-1:] != [line]:
            self.said.append(line)
            log = self.stage.sim_folder / "profile/AppData/Local/ds2vr/ds2vr.log"
            log.parent.mkdir(parents=True, exist_ok=True)
            log.write_text("".join(f"[2026-12-26 11:00:00.000] VR: his body in the scene: {each}\n" for each in self.said), encoding="utf-8")

    def answer(self, *words, patience=20):
        film, shut = self.film(), self.paused()
        if film:
            self.say()
        if words == ("scene",):
            if self.flaw == "old":
                return {"ok": False, "why": "no such command"}
            states = [6, 7, 65] * film + [30] * (shut and self.flaw != "unsaid")
            return {"ok": True, "states": states, "pair": "drawing" if film and not shut else "off", "shown": "window" if self.way == 1 else "around"}
        if words == ("menu",) and film:
            return {"ok": True, "known": True, "ready": True, "pages": [2, 16] if shut and self.flaw != "unsaid" else [], "mode": 0}
        if words == ("status",):
            return {"running": True, "faults": int(self.broke or self.flaw == "longfault" and self.skips > 0)}
        if words[:2] == ("set", "scene.only_menu"):
            self.only_menu = words[2] != "0"
            return {"ok": True}
        if words[:3] == ("panel", "set", "scene_way"):
            self.way = int(words[3]) if self.flaw != "refused" else self.way
            self.broke = self.broke or self.flaw == "faults" and self.way != 1
            return {"ok": True}
        row = super().answer(*words, patience=patience)
        if words == ("panel",):
            return {**row, "fit": {**row.get("fit", {}), "scene_way": self.way}}
        return {**row, "state": "screen" if self.way == 1 or shut else "eyes", "first_person": False} if film and words == ("vr", "status") else row

    def photograph(self, name, count=1, full=False):
        """A wall of upright marks with a nearer box. A film has other marks at every moment, and a pause does not."""
        self.time += .4
        moment = self.paused_at + 1 if self.paused() else self.time
        marks = numpy.random.default_rng(round(moment * 100)).integers(0, 255, (320, WIDTH), dtype=numpy.uint8)
        right = numpy.roll(marks, BEHIND - SCREEN - ASIDE, 1)
        if self.flaw != "level":
            box = slice(96, 224), slice(384 - ASIDE, 640 - ASIDE)
            right[box] = numpy.roll(marks, BEHIND - SCREEN - ASIDE - 14, 1)[box]
        for eye, pixels in (("left", marks), ("right", right)):
            Image.fromarray(pixels).save(self.stage.folder / f"{name}_{eye}.png")
        self.photographs.append(name)
        apart = self.way == 1 and self.flaw != "flat"
        layers = [{"type": "quad", "pixelsCoveredL": one, "pixelsCoveredR": other} for one, other in (((1, 0), (0, 1)) if apart else ((1, 1),))]
        return {"layerCount": len(layers), "layers": layers, "views": VIEWS}
