"""The wrist gauges as a person looks at them: how the text lies in the picture of each eye, and what the thumb opens from there."""
import math

from body_measure import camera
from human_motion import REST, Person, watch

SPAN = .16, .30  # metres: how far from the grip the gauges may stand, and the widest they are (a wider quad is another panel)


def seen_at(record, eye, point):
    """Where a point of the room falls in the picture of an eye, in pixels, and the pixels of a metre there."""
    *turn, qw = record["submittedProjectionViews"][eye]["orientation"]
    qx, qy, qz = (-c for c in turn)  # from the room into the eye
    v = [p - e for p, e in zip(point, record["views"][eye]["pos"])]
    t = [2 * c for c in (qy * v[2] - qz * v[1], qz * v[0] - qx * v[2], qx * v[1] - qy * v[0])]
    v = [a + qw * b + c for a, b, c in zip(v, t, (qy * t[2] - qz * t[1], qz * t[0] - qx * t[2], qx * t[1] - qy * t[0]))]
    left, right, up, down = (math.tan(math.radians(record["views"][eye]["fovDeg"][k])) for k in "lrud")
    scale = record["width"] / (right - left)
    return ((-v[0] / v[2] - left) * scale, (up + v[1] / v[2]) * record["height"] / (up - down), scale / -v[2]) if v[2] < -.05 else None


def text_tilt(path, x, y, half):
    """How far the gauges are turned in a picture around a point, clockwise, from -180 to 180 degrees, and how clear they are. The
    coral bar of Blood and the cyan one of Stamina are parallel lines, and Blood is the upper one for somebody who reads them."""
    import numpy as np
    from PIL import Image
    crop = Image.open(path).convert("RGB").crop([round(v) for v in (x - half, y - half, x + half, y + half)]).resize((200, 200))
    red, green, blue = (np.asarray(crop, float)[..., i] for i in range(3))
    disc = np.hypot(*(np.indices((200, 200)) - 99.5)) < 96
    bars = [Image.fromarray(np.uint8(np.clip(3 * colour, 0, 255) * disc)) for colour in (
        red - np.maximum(green, blue) - 8, np.minimum(green, blue) - red - 12)]
    found = []
    for angle in range(-90, 90, 3):  # turned back by the tilt, a bar fills one row
        sums = [np.asarray(bar.rotate(angle, resample=Image.Resampling.BILINEAR), float).sum(1) for bar in bars]
        sums = [np.convolve(rows, np.ones(4) / 4, "same") for rows in sums]  # a bar is thick, and the bright line round the gauges is not
        found.append((sums[0].max() * sums[1].max(), angle, int(sums[0].argmax()), int(sums[1].argmax())))
    score, angle, coral, cyan = max(found)
    clear = round(score / (sorted(found)[len(found) // 2][0] + 1), 1)
    return angle if coral < cyan else angle - 180 if angle > 0 else angle + 180, clear


class Wrist:
    HAND = -.06, 1.30, -.33

    def __init__(self, stage, seed=5):
        self.stage, self.person, self.rows, self.menus = stage, Person(stage, seed), [], []
        stage.note(gauges=self.rows, menus=self.menus)

    def raise_arm(self, slant=0):
        """The forearm comes up across the chest and the head turns down to it, the way a watch is read."""
        x, y, z = self.HAND
        head = (0, 1.7, 0, -math.degrees(math.atan2(x, -z)), math.degrees(math.atan2(y - 1.7, -z)) + 6, 0)
        self.person.act(.5, l=self.person.miss(watch(self.HAND, slant=slant)), head=head)
        self.person.act(.5)

    def lower_arm(self):
        self.person.act(.4, l=REST["l"], head=(0, 1.7, 0, 0, -4, 0))
        self.person.act(.4)

    def glance(self, name):
        """The left hand carried in front of the belly as it holds its controller, and a look down at it: no watch, just a glance. The
        back of that hand faces aside, 96 degrees from the eyes, where core::WristFacing shows no gauges (at 85 it lets them go)."""
        self.person.act(.5, l=(-.16, 1.18, -.36, 15, 30, 0), head=(0, 1.7, 0, 20, -45, 0))
        self.person.act(.6)
        self.read(name, None)

    def read(self, name, slant):
        """Where the gauges stand, how big they are, and how far the text is turned in each picture. Slant is that of the forearm
        of somebody who reads a watch, or None for the arm as it is."""
        stage = self.stage
        if slant is not None:
            self.raise_arm(slant)
        record = stage.picture(name, full=True)
        hand = record["handL"]["grip"]
        near = [layer for layer in record["layers"] if layer["type"] == "quad" and layer["sizeM"][0] < SPAN[1]
                and math.dist(layer["pose"], hand[:3]) < SPAN[0]]
        row = dict(look=name, slant=slant, quads=len(near), tilt=[], clear=[])
        self.rows.append(row)
        for eye, side in enumerate(("left", "right")) if near else ():
            at = seen_at(record, eye, near[0]["pose"])
            if at:
                tilt, clear = text_tilt(stage.folder / f"{name}_{side}.png", at[0], at[1], at[2] * near[0]["sizeM"][0] * .6)
                row["tilt"].append(int(tilt)), row["clear"].append(float(clear))
        row["size_m"] = near[0]["sizeM"] if near else None
        self.lower_arm()

    def height(self):
        frame = camera(self.stage)["frame"]
        return frame[4] - frame[22]

    def push(self, y, tab):
        """A thumb that pushes the stick up or down, a little askew, while the wrist is watched."""
        stage, person = self.stage, self.person
        self.raise_arm()
        standing = self.height()
        person.act(.16, turn=(person.rng.uniform(-.12, .12), y))
        opened = None
        for _ in range(8):
            person.act(.08)
            opened = opened or stage.ask("gun", "equipment").get("tab")
        person.act(.12, turn=(0, 0))
        person.act(1.1)
        lower = standing - self.height()
        self.menus.append(dict(push=y, want=tab, opened=opened, lower_m=round(lower, 2)))
        self.lower_arm()
        if lower > .25:  # give the next push a standing player
            person.act(.16, turn=(0, -1))
            person.act(1.2, turn=(0, 0))

    def verdict(self):
        stage = self.stage
        if any(row["quads"] and (len(row["tilt"]) < 2 or min(row["clear"]) < 4) for row in self.rows):
            stage.unknown(f"the bars of the gauges cannot be made out in the pictures: {self.rows}")
        read = [row for row in self.rows if row["slant"] is not None]
        stage.expect(all(row["quads"] == 1 for row in read), f"the gauges are on the wrist whenever it is read: {self.rows}")
        stage.expect(not any(row["quads"] for row in self.rows if row not in read), f"and not on a hand whose back faces aside: {self.rows}")
        stage.expect(all(abs(tilt + (row["slant"] or 0)) <= 30 for row in self.rows for tilt in row["tilt"]),
                     f"the text stands up for the eyes, within 30 degrees of the forearm: {[row['tilt'] for row in self.rows]}")
        stage.expect(all(row["size_m"][0] <= .11 for row in read), f"the gauges are no wider than a hand: {self.rows[0]['size_m']}")
        for row in self.menus:
            stage.expect(row["opened"] == row["want"], f"the stick at {row['push']} opens {row['want']}, not {row['opened']}")
            stage.expect(row["lower_m"] < .25, f"and the player does not crouch: {row['lower_m']} m lower")
