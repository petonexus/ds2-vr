"""Somebody who strikes the raised guard, and a game that writes notices (src/core/guard_feel.h and notice_pulse.h)."""
import math

from fake_native_control import NativeControlPlayer
from fake_player import Player


class BlowPlayer(NativeControlPlayer):
    """A blow with this push comes 3 s after the guard is up. The flaws: `calm` nobody strikes, `unready` the mod reads no blow, `mute`
    the hands feel none, `swapped` they feel the wrong side, `even` both the same, `far` the blow is a shot, `twice` two at once,
    and `shaken` the game shakes both hands as well."""

    def __init__(self, flaw="", push=(-2, 0, 0)):
        super().__init__()
        self.flaw, self.push, self.hits, self.guard_since, self.felt, self.game = flaw, push, [], None, 0, 0

    def wait(self, seconds):
        super().wait(seconds)
        if not {137, 138} <= self.flags():
            self.guard_since = None
            return
        self.guard_since = self.time if self.guard_since is None else self.guard_since
        if self.hits or self.flaw == "calm" or self.time - self.guard_since < 3:
            return
        for _ in range(2 if self.flaw == "twice" else 1):
            self.hits.append({"serial": len(self.hits) + 1, "tick": round(1000 * self.time), "kind": 5 if self.flaw == "far" else 475,
                              "before": [*self.push, 0], "after": [0, 0, 0, 0], "left": True, "right": False})
        if self.flaw in ("mute", "far"):
            return
        self.felt += 1
        level = math.hypot(*self.push[:2])
        near, from_right = min(1, .55 + .15 * level), -self.push[0] / level  # the fake looks along the world's second axis
        shares = [1 - .7 * max(from_right * side, 0) for side in (1, -1)]
        if self.flaw == "swapped":
            shares.reverse()
        if self.flaw == "even":
            shares = [1, 1]
        self.game = .8 if self.flaw == "shaken" else 0
        self.peaks = [max(self.game, near * share) for share in shares]

    def answer(self, *words, patience=20):
        if words == ("arms", "guard"):
            return {"ok": True, "count": len(self.hits), "hits": list(self.hits)}
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            said["guard_hits"] = {"ready": self.flaw != "unready", "others": 0, "kinds": [
                {"kind": self.hits[0]["kind"], "open": 0, "softened": 0, "stopped": len(self.hits), "felt": self.felt}] if self.hits else []}
        if words == ("rumble",):
            said.update(left_felt=self.game, right_felt=self.game)
        return said


class NoticePlayer(Player):
    """The flaws: `blind` the mod never looks, `unsure` it trusts one list in two, `dumb` a message is not felt, `both` hands feel it,
    `loud` it is as strong as a danger, `nervous` a line that is no message is felt, and `silent` the game writes no line at all. With
    `comes` a message (1) or a danger (2) comes in the second second."""

    def __init__(self, flaw="", comes=0, on=1):
        super().__init__()
        self.flaw, self.comes, self.panel.fit = flaw, comes, {**self.panel.fit, "watch_buzz": on}
        self.on, self.looks, self.lines, self.news, self.dangers = on, 0.0, 0, 0, 0

    def wait(self, seconds):
        super().wait(seconds)
        self.looks += 0 if self.flaw == "blind" else 10 * seconds
        if self.time > 1 and not self.lines and (self.comes or self.flaw == "nervous"):
            self.lines, self.news, self.dangers = 1, int(self.comes == 1), int(self.comes == 2)
            strong = (.35, .35, 1.0)[self.comes] if self.flaw != "loud" else 1.0
            left = strong if self.on and self.flaw != "dumb" else 0.0
            self.peaks = [left, left if self.flaw == "both" else 0.0]

    def answer(self, *words, patience=20):
        if words == ("arms", "cargo"):
            return {"ok": True, "back": ["11"] * self.back, "left": [], "right": []}
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            down = int(self.did["right"]["put_down"] > 0 and self.flaw != "silent")
            said["notices"] = {"looks": int(self.looks), "refused": int(self.looks / 2) if self.flaw == "unsure" else 0, "lines": self.lines + down,
                               "calls": 0, "news": self.news, "dangers": self.dangers, "others": 0,
                               "kinds": [{"urgency": 2, "icon": 7, "sound": 0, "came": down}] if down else []}
        if words == ("rumble",):
            said.update(left_felt=0, right_felt=0)
        return said
