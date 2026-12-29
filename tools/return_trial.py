"""A death on a copy of a save, and the way back to the body: in first person up to the choice, and on the screen behind it. The game ends
that way only once its notices have gone. The mod's first person holds them still, so many wait in line by then (issue 114). Those from before
the fall may not hold it up, and one that comes after it is still shown. Where the game keeps all this comes from a file of the lab, named by
DS2VR_TRIAL_PLACES."""
import json
import os
from pathlib import Path

from flock_trial import image_base

CHOICE, WAY, DEAD = 6, 10, (10, 15, 41, 42)  # a scene, the way back, and all that belongs to a player who is down (decima/menu.h)
BACK, SOON = 150, 1.0  # seconds for the whole way, and for the mod to give the picture back once the player is down
STILL = 30             # seconds that the game may stand without a frame
LINE, BLACK = 12, 15    # notices in line at the death, about three seconds each, and seconds that the black part behind the choice may last
OPENS, TURN = 15, 40   # seconds for both eyes to come up at the choice, and degrees that the head turns there
THERE, BEGUN, SHOWN, ALL = 1, 2, 4, 0xFFFFFFFF  # the flags of a notice, of one that begins to show and of one shown to its end, and every kind
SILENT = 12            # the sound of a notice that has none
IMAGE = 0xB000000      # more than the size of the game's file in memory: texts in there are not counted


class Way:
    def __init__(self, stage, places, base):
        self.stage, self.places, self.base, self.rows = stage, places, base, []

    def ask(self, what, address, *words):
        """The game answers at one of its frames, and while it loads none may come for some seconds."""
        end = self.stage.clock() + STILL
        while not (said := self.stage.ask(what, hex(address), *map(str, words))).get("ok"):
            if self.stage.clock() > end: self.stage.unknown(f"{what} at {address:#x} in the game's memory cannot be done: {said.get('why')}")
            self.stage.pause(.2)
        return said

    def read(self, address, width=8): return self.ask("read", address, width)["value"]

    def write(self, address, value): self.ask("write", address, value, 4)

    def follow(self, name):
        """The address at the end of a chain: every step but the last is a pointer."""
        first, *steps = self.places[name]
        at = self.base + first
        for step in steps: at = self.read(at) + step
        return at

    def player(self):
        """The game's own player among those it knows."""
        them = self.follow("players")
        first, count = self.read(them), self.read(them - 8, 4)
        for n in range(min(count, 8)):
            one = self.read(first + 8 * n)
            if not self.read(one + self.places["remote"], 4): return self.read(one + self.places["body"])
        self.stage.unknown("the game knows no player here")

    def blood(self):
        at = body = self.player()
        for step in self.places["life"]: at = self.read(at + step)
        if self.read(at + self.places["owner"]) != body: self.stage.unknown("this is not the life of the player")
        return at + self.places["blood"]

    def notices(self):
        """Where the flags of the kept notices are, the newest last, and the flags."""
        log, p = self.follow("notices"), self.places
        made, found = self.read(log + p["made"], 4), []
        for number in range(max(0, made - 100), made):
            at = log + p["first"] + number % 100 * p["each"]
            if self.read(at + p["number"], 4) == number: found.append((at + p["flags"], self.read(at + p["flags"], 4)))
        return found

    def wait_again(self, count):
        """As many notices stand in line as after a while of play in first person: the newest ones, as if nobody had seen them, and more of the
        same. They are common ones, neither urgent nor waited for by another part of the game, and of every kind: in this part the game shows some
        kinds only, and waits for no other."""
        if not (last := self.notices()[-count:]): self.stage.unknown("no notice is there to stand in line")
        for at, _ in last:
            entry = at - self.places["flags"]
            self.write(entry + self.places["urgency"], self.read(entry + self.places["urgency"], 4) & ~0xFF)
            self.write(entry + self.places["time"], 0)
            self.write(entry + self.places["kinds"], ALL)
            self.write(at, THERE)
        for _ in range(count - len(last)): self.one_more()
        return sum(not flags & SHOWN for _, flags in self.notices())

    def one_more(self, urgency=None):
        """The game says something new, as the newest notice said it, or with this urgency and no icon or sound of its own. Where the flags of it are."""
        log, p = self.follow("notices"), self.places
        made = self.read(log + p["made"], 4)
        old, new = (log + p["first"] + number % 100 * p["each"] for number in (made - 1, made))
        text = self.read(old)
        if text > 0xFFFF and not self.base <= text < self.base + IMAGE: self.write(text - 0x10, self.read(text - 0x10, 4) + 1)  # one more holds it
        told = {p["number"]: made, p["time"]: 0, p["kinds"]: ALL}
        if urgency is not None: told[p["urgency"]] = self.read(old + p["urgency"], 4) & 0xFF000000 | SILENT << 16 | urgency
        self.write(new + p["flags"], 0)
        for at in range(0, p["each"], 4):
            if at != p["flags"]: self.write(new + at, told.get(at, self.read(old + at, 4)))
        self.write(new + p["flags"], THERE)
        self.write(log + p["made"], made + 1)
        return new + p["flags"]

    def caused(self):
        """The last step waits only after a death that somebody caused, and blood that is gone by itself has no cause."""
        cause = self.read(self.follow("way") + self.places["data"]) + self.places["cause"]
        self.write(cause, self.read(cause, 4) & ~0xFFFF | 0x101)

    def now(self, began):
        vr, words = self.stage.ask("vr", "status"), self.read(self.follow("states"))  # the picture follows the state
        way = self.follow("way")
        row = dict(t=round(self.stage.clock() - began, 2), states=[bit for bit in (CHOICE, *DEAD) if words >> bit & 1], shown=vr["state"],
                   stage=self.read(way + self.places["stage"], 4), phase=self.read(self.read(way + self.places["data"]) + self.places["phase"], 1),
                   notices=self.read(self.follow("notices") + self.places["up"], 1))
        if not self.rows or {**row, "t": 0} != {**self.rows[-1], "t": 0}:
            self.rows.append(row)
            self.stage.note(way=self.rows)
        return row


def look_around(stage, way, began):
    """Out of his body he sees with both eyes, and they go with the head. The choice waits for him."""
    end = stage.clock() + OPENS
    while (row := way.now(began))["shown"] != stage.ready and stage.clock() < end: stage.pause(.2)
    stage.expect(row["shown"] == stage.ready, f"both eyes come up out of the body, before the choice: {row}")
    stage.look("outside")
    stage.head(TURN)
    stage.pause(1)
    stage.picture("outside-turned")
    stage.head()
    stage.pause(.5)


def run(stage):
    if not (places := os.environ.get("DS2VR_TRIAL_PLACES")): stage.broken("DS2VR_TRIAL_PLACES names no file with the places of the game")
    way = Way(stage, json.loads(Path(places).read_text(encoding="utf-8")), image_base(stage.pid))
    blood = way.blood()
    stage.note(blood=stage.ask("vitals").get("blood"), notices=(line := way.wait_again(LINE)))
    if line < LINE: stage.unknown(f"only {line} notices stand in line")
    stage.look("alive")
    way.write(blood, 0)
    began = stage.clock()
    down = held = on_way = left = out = None
    late, begun, read = None, False, False  # the flags of a notice from after the fall, whether it was seen on its way, and its picture taken
    asked = False
    taken = None  # since when the picture belongs to the game
    try:
        while (row := way.now(began))["t"] < BACK:
            bad = set(row["states"]) & set(DEAD)
            if bad and down is None: down = row["t"]
            if down is None and row["t"] > 15: stage.unknown("the game does not take a player without blood for dead")
            if not bad or row["states"] == [WAY] and row["stage"] == 0: taken = None
            elif taken is None: taken = row["t"]
            elif row["t"] > taken + SOON:
                stage.expect(row["shown"] != stage.ready, f"no first person while the player is down: {row}")
            on_way = on_way or WAY in bad
            if asked and row["stage"] == 0: left = row["t"]  # the choice is made, and the black part follows
            elif left and out is None and row["stage"] != 1: out = row["t"]
            if asked and late is None and CHOICE in row["states"] and row["shown"] != stage.ready: late = way.one_more()
            if late and not begun: begun = way.read(late, 4) & (BEGUN | SHOWN) == BEGUN
            if begun and row["notices"] and not read:  # its panel comes up nearly a second after it begins, and fades in
                read = True
                stage.pause(.8)
                stage.picture("notice")
            if on_way and row["stage"] == 0 and (held is None or row["t"] > held + 4):  # A for the scene, then X for the choice it ends with
                scene = CHOICE in row["states"]
                if not scene and not asked:
                    look_around(stage, way, began)
                    way.caused()
                stage.press("a" if scene else "x", 1500)
                asked, held = asked or not scene, stage.clock() - began
            if on_way and not bad and row["shown"] == stage.ready: break
            stage.pause(.1)
    finally:
        stage.neutral()
    stage.look("back")
    stage.expect(on_way and row["t"] < BACK, f"the player is back in his body, with both eyes, after {row['t']} s: {row}")
    stage.note(back_s=row["t"], down_s=down, black_s=round(out - left, 2) if out else None)
    if not out or not late: stage.unknown("the part behind the choice was not seen")
    stage.expect(begun and read and way.read(late, 4) & SHOWN, "a notice from after the fall is still shown")
    stage.pause(5)
    stage.expect(stage.ask("vr", "status")["state"] == stage.ready, "and both eyes stay")
    stage.game_menu()
    stage.until("the game's menu after the way back", lambda: stage.ask("menu").get("pages") and stage.ask("vr", "status")["state"] != stage.ready, 6)
    stage.pause(1.5)  # it opens with a movement, and a button pressed meanwhile is lost
    stage.press("menu")
    stage.until("both eyes after the menu", lambda: stage.ask("vr", "status")["state"] == stage.ready, 15)
    stage.expect(out - left < BLACK, f"at most {BLACK} s: {out - left:.1f} s of black behind the choice")
