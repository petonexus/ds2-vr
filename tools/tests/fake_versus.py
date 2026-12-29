"""A stand-in game that draws thirty pairs a second under any way of making frames, and a simulator that keeps bursts of pictures."""
import json
from pathlib import Path
from unittest import mock

import numpy as np
from PIL import Image

import gpu_meter
import head_way
from fake_player import Player, png


class VersusPlayer(Player):
    PAIRS, SENT = 30, 90  # a second

    def __init__(self, own=False, makes=True, layer=False):
        super().__init__()
        self.own, self.makes, self.layer, self.asked, self.serial = own, makes, layer, {}, 0
        self.stops = []  # times at which the whole game stands still for three seconds
        self.stage.sim_folder = Path(self.stage.folder) / "run"
        (self.stage.sim_folder / "capture").mkdir(parents=True)
        self.stage.sim_sample.side_effect = self.stage.sim_forget.side_effect = self.simulate
        self.stage.arrived.side_effect = self.pictures

    def clock(self):
        return self.time

    def wait(self, seconds):
        self.time += seconds
        if self.stops and self.time >= self.stops[0]:
            self.time = self.stops.pop(0) + 3

    def simulator(self):
        return {**super().simulator(), "endFrames": round(self.time * self.SENT), "captureFailures": 0}

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("capture "):
                _, what, value = line.split(" ", 2)
                self.asked[what] = value
            elif not line.startswith(("head orbit", "head to", "hand l to", "hand r to")):
                super().simulate(line)

    def answer(self, *words, patience=20):
        if words != ("vr", "status"):
            return super().answer(*words, patience=patience)
        pairs = round(self.time * self.PAIRS)
        return {**super().answer(*words, patience=patience), "pairs": pairs, "frames": round(self.time * self.SENT), "own_frames": self.own,
                "frame_generation": self.layer, "own_made": 2 * pairs if self.own and self.makes else 0}

    def pictures(self, capture, tag, failures, count):
        assert (self.asked["tag"], int(self.asked["next"])) == (tag, count), f"{tag} was not asked for"
        width, height = map(int, self.asked["size"].split())
        assert width * height * 8 * (count + 1) <= 384 << 20, "the simulator refuses it: finite capture exceeds the 384 MiB pixel budget"
        stems, side = [], 104 if int(self.asked["size"].split()[0]) > 1000 else 8
        for _ in range(count):
            self.serial += 1
            stems.append(f"{tag}_f{self.serial:06}" if count > 1 else tag)
            for eye in ("left", "right"):
                (capture / f"{stems[-1]}_{eye}.png").write_bytes(png(side, side, (40, 80, 40)))
            (capture / f"{stems[-1]}.json").write_text(json.dumps({
                "displayTimeNs": self.serial * 11111111, "head": {"ypr": [0, 0, 0], "quat": [0, 0, 0, 1]}, "handR": {"grip": [0, 1.5, -.4]},
                "views": [{"fovDeg": {"l": -50, "r": 50, "u": 50, "d": -50}}] * 2,
                "submittedProjectionViews": [{"position": [x, 1.7, 0], "orientation": [0, 0, 0, 1], "fovRadians": [-.9, .9, .9, -.9]} for x in (-.03, .03)]}))
        return stems, {}


class HandPlayer(VersusPlayer):
    """The picture shows the right hand `late` seconds after the simulator moved it: a patch of its own pattern, or with `flat` another colour
    for the outer place. With the setting `sooner_hands` it is `sooner` seconds less late, and goes `past` centimetres too far where the hand
    stops, for 60 ms."""
    flat, sooner, past, on = True, .025, 0, False
    PATTERN = np.random.default_rng(1).integers(0, 255, (42, 60), np.uint8)

    def __init__(self, late=.05):
        super().__init__(own=True)
        self.late, self.moves, self.asked_at = late, [(-1e9, .05)], 0

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("hand r grip pose "):
                self.moves.append((self.time, float(line.split()[4])))
            if line.startswith("hand r to grip "):
                there, last, ms = float(line.split()[4]), self.moves[-1][1], int(line.split()[-1])
                self.moves += [(self.time + ms * step / 15000, last + (there - last) * step / 15) for step in range(1, 16)]
            if line.startswith("capture next"):
                assert 1 <= int(line.split()[2]) <= 32, "the simulator keeps 32 pictures in a row at most"
                self.asked_at = self.time
        super().simulate(*lines)

    def hand(self, at):
        return [x for since, x in self.moves if since <= at][-1]

    def answer(self, *words, patience=20):
        if words[:3] != ("panel", "set", "sooner_hands"):
            return super().answer(*words, patience=patience)
        self.on = words[3] == "1"
        return {"ok": True}

    def hand_in(self, at):
        """200 wide, 0.13 at 140, two of its columns to a centimetre."""
        stopped = 0 <= at - self.moves[-1][0] < .06 and len(self.moves) > 20
        picture, left = np.full((214, 200), 90, np.uint8), 130 + round(200 * (self.hand(at) - .13) - 2 * self.past * stopped * self.on)
        seen = self.PATTERN[:, :max(0, 200 - left)]
        picture[122:164, left:left + seen.shape[1]] = seen
        return Image.fromarray(picture)

    def pictures(self, capture, tag, failures, count):
        stems, stopped = super().pictures(capture, tag, failures, count)
        for number, stem in enumerate(stems):
            at = self.asked_at + number / self.SENT
            record = json.loads((capture / f"{stem}.json").read_text(encoding="utf-8"))
            record["handR"]["grip"][0] = self.hand(at)
            (capture / f"{stem}.json").write_text(json.dumps(record), encoding="utf-8")
            for eye in ("left", "right"):
                if self.flat:
                    (capture / f"{stem}_{eye}.png").write_bytes(png(24, 24, (220, 80, 40) if self.hand(at - self.late) > .2 else (40, 80, 40)))
                else:
                    self.hand_in(at - self.late + self.sooner * self.on).save(capture / f"{stem}_{eye}.png", compress_level=1)
        return stems, stopped


class HeadPlayer(VersusPlayer):
    """The picture is of where the head was `late` seconds before, or with `own.place` 1 `gained` seconds after that; then every other one is `shakes`
    pixels aside, and a pair costs the card `more` than 20 ms. The card holds `card_mb`."""
    late, gained, on, shakes, more, card_mb = .08, .08, True, 0, .1, 13000
    bursts, flat = 0, -1  # the one time asked for pictures, of all, that the game has the camera and shows a flat screen
    WALL = np.random.default_rng(2).integers(0, 255, (100, 260), np.uint8)

    def __init__(self):
        super().__init__(own=True)
        self.ways, self.asked_at, self.ran, self.weighed = [(-1e9, 0., 0., 0.)], 0, 0, 0
        self.card = mock.patch.multiple(head_way, CardTime=lambda: mock.Mock(read=self.weigh), gpu_meter=mock.Mock(held=self.whole))

    def whole(self, stage):
        with mock.patch.object(gpu_meter.meter, "read", lambda: {"used_mb": self.card_mb}): return gpu_meter.held(stage)

    def weigh(self):
        pairs = round(self.time * self.PAIRS)
        self.ran, self.weighed = self.ran + (pairs - self.weighed) * (20 + self.more * self.on), pairs
        return {(self.stage.state().get("pid"), 0, "3D"): self.ran * 1e4}, 0, 0

    def simulate(self, *lines):
        for line in lines:
            if line.startswith(("head pose ", "head to ")):
                to, x, *_, last = line.split()[1:]
                self.ways.append((self.time, self.head(self.time) if to == "to" else float(x), float(x), int(last) / 1000 if to == "to" else 0))
            if line.startswith("capture next"):
                self.asked_at = self.time
        super().simulate(*lines)

    def head(self, at):
        since, start, end, took = [way for way in self.ways if way[0] <= at][-1]
        part = min(1, (at - since) / took) if took else 1
        return start + (end - start) * part * part * (3 - 2 * part)

    def answer(self, *words, patience=20):
        if words[:2] != ("set", "own.place"):
            return super().answer(*words, patience=patience)
        self.weigh()
        self.on = words[2] == "1"
        return {"ok": True}

    def pictures(self, capture, tag, failures, count):
        stems, stopped = super().pictures(capture, tag, failures, count)
        for number, stem in enumerate(stems):
            at = self.asked_at + number / self.SENT
            record = json.loads((capture / f"{stem}.json").read_text(encoding="utf-8"))
            record["head"]["pos"] = [self.head(at), 1.7, 0]
            record["layers"] = [{"type": "quad" if self.bursts == self.flat else "projection"}]
            (capture / f"{stem}.json").write_text(json.dumps(record), encoding="utf-8")
            left = 60 + round(300 * self.head(at - self.late + self.gained * self.on)) + self.shakes * self.on * (number % 2)
            for eye in ("left", "right"):
                Image.fromarray(self.WALL[:, left:left + 140]).save(capture / f"{stem}_{eye}.png", compress_level=1)
        self.bursts += 1
        return stems, stopped
