"""A stand-in board that goes at full speed over sand, with the mod's own pictures between two pairs and his shadow before him."""
import json
from pathlib import Path

import numpy as np
import stage as stages
from PIL import Image

from fake_board_jump import BoardJumpPlayer


class BoardStripPlayer(BoardJumpPlayer):
    """The shadow ends at a level line in the pictures of the kind `cut`: 0 for a drawn one, 1 and 2 for the made ones after it. The simulator takes
    WRITES seconds for a picture and refuses every order until then. Flaws: `usual` makes no pictures of its own, `bare` has no shadow, `slow` a board
    that crawls, `stale` a simulator whose state lags, `lossy` one that never sees every second order, `wall` something in his way after two pictures."""
    AHEAD = 40  # frames that the headset had before the mod counted
    WRITES = .6

    def __init__(self, flaw="", cut=()):
        super().__init__("")
        self.strip, self.cut, self.asked, self.held_at = flaw, cut, {}, None
        self.writing, self.written, self.orders, self.refused, self.stands = None, [], 0, 0, None
        self.stage.sim_folder = Path(self.stage.folder) / "run"
        (self.stage.sim_folder / "capture").mkdir(parents=True)
        self.stage.arrived.side_effect = self.arrived
        self.stage.sim_forget.side_effect = self.simulate

    def clock(self):
        self.time += .001  # the game answers a question within some milliseconds, on a thread of its own
        return self.time

    def shown_frames(self):
        return int((self.time if self.held_at is None else self.held_at) * 90) + 1

    def simulator(self):
        self.write()
        return {**super().simulator(), "recommendedViews": [{"width": 2064, "height": 2208}] * 2, "captureFailures": 0,
                "captureFiniteOutstanding": int(self.writing is not None), "endFrames": self.shown_frames() + self.AHEAD - 3 * (self.strip == "stale")}

    def simulate(self, *lines):
        self.write()
        if any(line.startswith("capture next") for line in lines):
            self.orders += 1
            if self.strip == "lossy" and self.orders % 2 == 0: return
        for line in lines:
            if line.startswith("capture "):
                _, what, value = line.split(" ", 2)
                if self.writing:
                    self.refused += what == "next"
                    continue
                self.asked[what] = value
                if what == "next": self.writing = self.asked["tag"], self.shown_frames() + 1, self.time + self.WRITES
            elif line.startswith("pace "):
                self.held_at = self.time if line == "pace step" else None
            else:
                super().simulate(line)

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            count = self.shown_frames()
            plain = (count + 2) // 3  # 1, 4, 7 ... are drawn
            said.update(own_frames=self.strip != "usual", own_plain=plain, own_made=count - plain, own_beyond=0)
        if words[:2] == ("path", "marks") and self.strip != "slow":
            for frame in said["frames"]: frame[20:22] = [8 * value for value in frame[20:22]]
            if self.strip == "wall" and len(self.written) >= 2: self.stands = self.stands or said["frames"][-1][20:22]
            for frame in said["frames"] if self.stands else (): frame[20:22] = self.stands
        return said

    def write(self):
        """The picture that the simulator has at work, once its time is over."""
        if not self.writing or self.time < self.writing[2]: return
        (tag, number, _), self.writing, capture = self.writing, None, self.stage.sim_folder / "capture"
        sand = np.random.default_rng(number).integers(190, 210, (276, 258), np.uint8)
        if self.strip != "bare": sand[-40:, 100:140] = 85
        if (number - 1) % 3 in self.cut: sand[-8:] = 200
        for eye in ("left", "right"): Image.fromarray(sand).save(capture / f"{tag}_{eye}.png")
        (capture / f"{tag}.json").write_text(json.dumps({"frameIndex": number + self.AHEAD}))
        self.written.append(number)

    def arrived(self, capture, tag, failures, count):
        end = self.time + 20
        while not (capture / f"{tag}.json").exists():
            if self.time > end: raise stages.Broken("no picture from the simulator in 20 s")
            self.wait(.02), self.write()
        return [tag], {}
