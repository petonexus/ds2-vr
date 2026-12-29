"""How long the dark of a faint lasts, and what each part of it waits for (issue 114): once in the headset and once with VR off, second by second.
Both of his defeats of 25 December 2026 were faints and not deaths, 21.4 and 21.9 s of black. Enemies caused them, and no scene has any. Here he is
smothered with little blood left: the game remembers at the start of a faint that it was the breath, so that should end in one. Never tried when
this was written. Where the game keeps all this comes from the file that DS2VR_TRIAL_PLACES names."""
import dark_trial
import gate_trial
from return_trial import SHOWN

DIED, FAINTED, DARK = 41, 42, 15  # states of the game: dead, down in a faint, and from the end of the fade to the light
FALLS, LIMIT, SIGN = 40, 120, 4   # seconds until he is down, for the whole faint, and in the dark before the picture is taken
LITTLE, SMOTHERED = 0x3F800000, 0x14  # blood, 1.0, and the marks of a player whose breath is taken and has run out
LOADS = 2  # the stage of the faint that loads the new place, waits for its sound, and then for the notices


class Faint(dark_trial.Dark):
    def smother(self, life):
        self.write(life + self.places["breath"], 0)
        marks = life + self.places["smothered"]
        self.write(marks, self.read(marks, 4) | SMOTHERED)

    def look(self, began):
        shown, words, machine = self.stage.ask("vr", "status")["state"], self.read(self.follow("states")), self.follow("faint")
        ours = self.read(machine) == self.base + self.places["faint_table"]
        row = dict(t=round(self.stage.clock() - began, 2), states=[bit for bit in (DARK, DIED, FAINTED) if words >> bit & 1], word=hex(words), shown=shown,
                   stage=self.read(machine + self.places["faint_stage"], 4) if ours else None,
                   notices=self.read(self.follow("notices") + self.places["up"], 1))
        if not self.rows or {**row, "t": 0} != {**self.rows[-1], "t": 0}:
            self.rows.append(row)
            self.stage.note(faint=self.rows)
        return row


def run(stage, flat):
    way, back = dark_trial.ready(stage, Faint), "off" if flat else stage.ready
    signs = lambda: stage.ask("vr", "status").get("dark_frames", 0)
    if flat: gate_trial.flat(stage)
    stage.pause(dark_trial.PLAY)
    blood, before, at = way.blood(), signs(), {}
    way.fall()
    way.write(blood, LITTLE)
    began = stage.clock()
    while (row := way.look(began))["t"] < LIMIT:
        t, states = row["t"], row["states"]
        if DIED in states: stage.unknown(f"he died of it and did not faint: {row}")
        if not at and not states:
            if t > FALLS: stage.unknown("nothing made him faint: the breath is not the way, and it takes a save beside enemies")
            way.smother(blood - way.places["blood"])
        if FAINTED in states or DARK in states: at.setdefault("down", t)
        if at: way.listen(t)
        if DARK in states:
            at.setdefault("dark", t)
            if row["stage"] == LOADS: at.setdefault("loads", t)
            if not flat and "picture" not in at and t > at["dark"] + SIGN:
                at["picture"] = t
                stage.picture("dark", full=True)
        elif "dark" in at: at.setdefault("light", t)
        if "light" in at and not states and row["shown"] == back: break
        stage.pause(.1)
    told = [one for one in way.told.values() if one.get("flags", 0) & SHOWN and one.get("begun", 0) >= at.get("dark", LIMIT)]
    stage.note(flat=flat, at=at, told=way.told)
    stage.expect("light" in at and row["t"] < LIMIT, f"the light and the player come back after the faint: {row}")
    first = min((one["begun"] for one in told), default=at["light"])
    parts = {"fade": at["dark"] - at["down"], "dark": at["light"] - at["dark"], "before the notices": first - at["dark"],
             "notices": at["light"] - first, "to the end": row["t"] - at["light"]}
    stage.note(seconds={name: round(value, 2) for name, value in parts.items()})
    if flat: gate_trial.headset(stage)
    else: stage.expect(signs() > before, "the light that breathes shows in the dark")
    stage.picture("after")
