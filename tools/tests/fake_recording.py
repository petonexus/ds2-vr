"""A stand-in game with the steady window for a recorder."""
from fake_player import Player


class RecordingPlayer(Player):
    PAIRS, WINDOW = 36, 60  # a second

    def __init__(self):
        super().__init__()
        self.recording, self.obs, self.cost, self.misses, self.stays_open = False, False, 0, 0, False
        self.tally, self.whole, self.since = dict.fromkeys(("copied", "skipped", "drawn", "late", "pulled", "work_us"), 0), 0.0, 0.0

    def clock(self):
        return self.time

    def wait(self, seconds):
        self.time += seconds

    def simulate(self, *lines):
        return None if lines[0].startswith("head orbit") else super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "record.window"):
            self.pass_time()
            self.recording = words[2] == "1" or self.stays_open and self.recording
            return {"ok": True}
        if words != ("vr", "status"):
            return super().answer(*words, patience=patience)
        self.pass_time()
        return {**super().answer(*words, patience=patience), "pairs": round(self.whole), "recording": {"open": self.recording or self.obs, **self.tally}}

    def pass_time(self):
        took, self.since = self.time - self.since, self.time
        pairs = took * (self.PAIRS - self.cost * self.recording)
        self.whole += pairs
        if self.recording:
            missed = pairs * self.misses
            for key, more in dict(copied=pairs - missed, skipped=missed, drawn=took * self.WINDOW, work_us=took * self.WINDOW * 400).items():
                self.tally[key] += round(more)
