"""Synthetic native observations for the cargo flight trials."""
import math

from fake_player import Player


class CargoFlightPlayer(Player):
    def __init__(self):
        super().__init__()
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)
        self.cargo_id = None
        self.cargo_baseline = 0
        self.piece_trace = None

    def wait(self, seconds):
        start = self.where[:]
        super().wait(seconds)
        if self.speed < 0:
            self.where = [a - (b - a) for a, b in zip(start, self.where)]

    def answer(self, *words, patience=20):
        if words[:3] == ("arms", "cargo", "trace") and len(words) == 6 and words[4] == "stop":
            self.piece_trace = None
            return {"ok": True}
        if words[:2] == ("arms", "cargo") and len(words) in (4, 5):
            _, _, command, piece, *after = words
            if command == "track":
                self.piece_trace = piece, self.did["right"]["thrown"]
                return {"ok": piece == self.cargo_id, "piece_id": piece, "capture": 1}
            if self.piece_trace and self.piece_trace[0] == piece:
                spin = math.copysign(4, turn) if (turn := self.hands[1][3]) else 0
                trace = trajectory(piece, self.did["right"]["thrown"] > self.piece_trace[1], spin)
                trace["offset"] = int(after[0]) if after else 0
                trace["samples"] = trace["samples"][trace["offset"]:]
                return trace
            return {"ok": False}
        answer = super().answer(*words, patience=patience)
        if words == ("arms", "drop") and self.in_hand:
            self.cargo_id = str(2**57 + self.did["right"]["put_down"])
            self.cargo_baseline = self.did["right"]["thrown"]
        if words == ("arms",):
            hand = answer["cargo"]["right"]
            if hand["held_id"]:
                hand.update(held_id=self.cargo_id, held_tick=int(self.time * 1000))
            elif self.cargo_id and hand["put_down"]:
                hand.update(put_down_id=self.cargo_id, nearest_id="321")
                if hand["thrown"] > self.cargo_baseline:
                    hand["thrown_id"] = self.cargo_id
        return answer


def trajectory(piece, throwing=True, spin=0, speed=3):
    def sample(ms, held):
        t = max(0, min(.4, (ms - 101) / 1000))
        y, z = (speed * t, max(0, .65 + t - 8.5 * t**2)) if throwing else (0, 0)
        if held:
            y, z = 0, .65
        a = spin * t
        return {"tick": ms, "piece_id": piece, "phase": "held" if held else "world",
                "position": [0, y, z], "axes": [[math.cos(a), math.sin(a), 0], [-math.sin(a), math.cos(a), 0], [0, 0, 1]]}
    frames = [sample(ms, ms < 100) for ms in range(1, 2500, 25)]
    result = {"ok": True, "piece_id": piece, "capture": 1, "offset": 0,
              "total": len(frames), "read_at": frames[-1]["tick"], "samples": frames}
    if throwing:
        result.update(release_tick=90, velocity=[0, speed, 1], wrist_spin=[0, 0, spin])
    return result
