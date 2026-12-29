"""How long the dark behind the choice of the way back lasts, and what the game says meanwhile (issue 114): once in the headset, and once with
VR off, where the mod does not touch the notices. The same fall and the same presses, and nothing is put in line and no notice is made by the
trial. Those two measure only. Then three deaths in a row, and his body as he comes near it. Where the game keeps all this comes from the file
that DS2VR_TRIAL_PLACES names."""
import json
import os
from pathlib import Path

import gate_trial
from flock_trial import image_base
from return_trial import BACK, BEGUN, CHOICE, DEAD, SHOWN, WAY, Way

PLAY, CHOOSES = 20, 8  # seconds in the world before the fall, and seconds that he looks around before he chooses
SIGN = 4  # seconds into the dark: the light that breathes is up by then
AT_BODY = -3, -32  # degrees to the left and up, where his body floats at slope-2 when the choice comes (26 December 2026)
FLAT_DARK = 11  # seconds: with VR off it lasted 8.9 to 10.3 in three runs of 25 December 2026


class Dark(Way):
    def __init__(self, *known):
        super().__init__(*known)
        self.told, self.line, self.next = {}, [], 0

    def place(self, number): return self.follow("notices") + self.places["first"] + number % 100 * self.places["each"]

    def newest(self): return self.read(self.follow("notices") + self.places["made"], 4)

    def fall(self):
        """What the game has said and not yet shown to its end, and the number of what it says next."""
        self.next = made = self.newest()
        self.line = [made - back for back, (_, flags) in enumerate(reversed(self.notices()), 1) if not flags & SHOWN]
        self.told = {number: self.one(number, 0) for number in self.line}

    def one(self, number, t): return {"made": t, "what": self.read(self.place(number) + self.places["what"], 4), "kind": hex(self.read(self.place(number) + self.places["urgency"], 4))}

    def listen(self, t):
        for number in range(self.next, made := self.newest()): self.told[number] = self.one(number, t)
        self.next = made
        for number, one in self.told.items():
            if "over" in one: continue
            flags = self.read(self.place(number) + self.places["flags"], 4)
            if flags != one.get("flags"): one["flags"], one["marks"] = flags, one.get("marks", []) + [(t, flags)]
            if flags & BEGUN: one.setdefault("begun", t)
            if flags & SHOWN: one["over"] = t


def ready(stage, kind=Dark):
    if not (places := os.environ.get("DS2VR_TRIAL_PLACES")): stage.broken("DS2VR_TRIAL_PLACES names no file with the places of the game")
    return kind(stage, json.loads(Path(places).read_text(encoding="utf-8")), image_base(stage.pid))


def death(stage, way, back, press, out_of_body=None, in_dark=None):
    """One death and the way back. Seconds of it and of its dark, what the game told on the way, and when its notice panel went up (1) or down (0).
    `out_of_body` is called once, before the choice is made, and `in_dark` once behind it."""
    way.fall()
    line, first = len(way.line), len(way.rows)
    stage.note(line=line)
    way.write(way.blood(), 0)
    began, down, chooses, asked, held, dark, end = stage.clock(), False, None, False, None, None, None
    while (row := way.now(began))["t"] < BACK:
        bad = set(row["states"]) & set(DEAD)
        down = down or bool(bad)
        if not down and row["t"] > 15: stage.unknown("the game does not take a player without blood for dead")
        if down: way.listen(row["t"])
        if row["stage"] == 1 and dark is None: dark = row["t"]
        if dark is not None and end is None and row["stage"] != 1: end = row["t"]
        if in_dark and dark is not None and end is None and row["t"] > dark + SIGN:
            in_dark()
            in_dark = None
        if WAY in bad and row["stage"] == 0 and (held is None or row["t"] > held + 4):  # A for a scene, then X for the choice
            scene = CHOICE in row["states"]
            if not scene and chooses is None: chooses = row["t"]
            if scene or row["t"] > chooses + CHOOSES:
                if not scene and not asked:
                    if out_of_body: out_of_body()
                    way.caused()
                press("a" if scene else "x")
                asked, held = asked or not scene, stage.clock() - began
        if down and not row["states"] and row["shown"] == back: break  # with VR off a scene looks no other than the world
        stage.pause(.1)
    if back != "off": stage.neutral()
    stage.note(told=way.told, back_s=row["t"], dark=[dark, end], dark_s=round(end - dark, 2) if end else None)
    stage.expect(row["t"] < BACK, f"the player is back in his body after {row['t']} s: {row}")
    if not end: stage.unknown("the part behind the choice was not seen")
    stage.pause(5)
    stage.expect(not way.now(began)["states"] and stage.ask("vr", "status")["state"] == back, "and he stays there")
    panel = [(0, way.rows[first - 1]["notices"])] if first else []
    for one in way.rows[first:]:
        if not panel or panel[-1][1] != one["notices"]: panel.append((one["t"], one["notices"]))
    return {"line": line, "back_s": row["t"], "dark_s": round(end - dark, 2), "dark": [dark, end], "told": way.told, "panel": panel}


def run(stage, flat):
    way, back = ready(stage), "off" if flat else stage.ready
    way.blood()
    if flat: gate_trial.flat(stage)
    press = (lambda button: gate_trial.tap(stage, button, 1500)) if flat else (lambda button: stage.press(button, 1500))
    stage.pause(PLAY)
    stage.note(flat=flat)
    death(stage, way, back, press)
    if flat: gate_trial.headset(stage)
    stage.picture("after")


def thrice(stage):
    """He dies three times in a row and comes back every time, no dark lasts longer than the longest seen with VR off, and the menu opens after it."""
    way, rows = ready(stage), []
    for _ in range(3):
        stage.pause(PLAY)
        rows.append(death(stage, way, stage.ready, lambda button: stage.press(button, 1500)))
        stage.note(deaths=rows)
        stage.picture(f"back-{len(rows)}")
    stage.game_menu()
    stage.until("the game's menu after the third way back", lambda: stage.ask("menu").get("pages"), 6)
    stage.pause(1.5)
    stage.press("menu")
    stage.until("both eyes after the menu", lambda: stage.ask("vr", "status")["state"] == stage.ready, 15)
    stage.expect(all(row["dark_s"] < FLAT_DARK for row in rows), f"each dark lasts less than {FLAT_DARK} s: {[row['dark_s'] for row in rows]}")


def near_body(stage):
    """Out of his body, before the choice, he looks at it and glides up to it, until the game would let it fade. How it looks is for the eye, in the
    pictures `near-N`: that it stays was seen in his headset (25 December 2026, 48:20), so not to come near it ends nothing here. What the game writes
    there is drawn over both eyes, and in the dark behind the choice a light breathes: `dark`."""
    way = ready(stage)
    kept = lambda: stage.ask("people")["body_kept"]
    drawn = lambda name: stage.ask("vr", "status").get(name, 0)
    signs = drawn("dark_frames")

    def close():
        before, seen, marks = kept(), [], drawn("way_frames")
        stage.look("body")
        stage.head(*AT_BODY)
        for n in range(6):
            stage.pause(.5)
            stage.stick(0, 1)
            stage.pause(1)
            stage.stick(0, 0)
            seen.append(kept() - before)
            stage.picture(f"near-{n}", full=True)
            if seen[-1]: break
        stage.head()
        stage.note(body_kept=seen, others=stage.ask("people")["outside_others"])
        stage.expect(drawn("way_frames") > marks, "what the game writes over his body is laid over both eyes")

    stage.pause(PLAY)
    stage.ask("set", "idea.bodystays", "1")
    death(stage, way, stage.ready, lambda button: stage.press(button, 1500), close, lambda: stage.picture("dark", full=True))
    stage.expect(drawn("dark_frames") > signs, "the light that breathes shows in the dark behind the choice")
    after = kept()
    stage.pause(3)
    stage.expect(kept() == after, "back in his body the game does with it as it always does")
