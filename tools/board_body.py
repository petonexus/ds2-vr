"""How much the body of a rider moves in his view on the board: as the game poses it, and as it is drawn."""
import math


def vector(value):
    return [value[key] for key in "xyz"] if isinstance(value, dict) else list(value)


def places(record, eyes, axes):
    """The middle of the shoulders, the hips and both feet from the resting eyes, in centimetres to the right, up and back, and the
    degrees that the chest faces to the left of the view, that its shoulders tip over and that the trunk leans to the right in it."""
    def seen(at):
        return [round(100 * sum((a - e) * b for a, e, b in zip(at, eyes, axes[key]))) for key in ("right", "up", "back")]

    left, right = (vector(record["joints"][f"{side}_shoulder"]["model"]) for side in ("left", "right"))
    # The model leans with the board, and the view does not.
    across, up, back = (sum((b - a) * c for a, b, c in zip(left, right, axes[key])) for key in ("right", "up", "back"))
    lower = {key: seen(vector(at)) for key, at in (record.get("legs") or {}).items() if key == "hips" or key.endswith("_foot")}
    shoulders = seen([(a + b) / 2 for a, b in zip(left, right)])
    trunk = [a - b for a, b in zip(shoulders, lower.get("hips", [shoulders[0], shoulders[1] - 1, 0]))]
    return dict(shoulders=shoulders, **lower, faces=round(math.degrees(math.atan2(-back, across))),
                leans=round(math.degrees(math.atan2(up, math.hypot(across, back)))), trunk=round(math.degrees(math.atan2(trunk[0], trunk[1]))))


def spread(values):
    return max(values) - min(values)


class BoardBody:
    def __init__(self, stage):
        self.stage, self.rows, self.eyes, self.frame, self.phase = stage, [], [], 0, "before"
        stage.note(board_body=self.rows, board_eyes=self.eyes)
        stage.ask("path", "start")

    def follow_eyes(self, what):
        """The eyes of every frame since the last time, in centimetres: over the rider's root, in the world, and how far to the side of
        that root the game's own camera is."""
        for row in self.stage.ask("path", str(self.frame))["frames"]:
            self.frame = row[0]
            if len(row) > 28:
                self.eyes.append([what, round(row[1]), *(round(100 * cm, 1) for cm in (row[13] - row[22], row[13], math.dist(row[2:4], row[20:22])))])

    def sample(self, what, afoot=False):
        """Writes down where he is now, and tells whether he is on the board."""
        self.follow_eyes(what)
        arms = self.stage.ask("arms")
        board, before, written = bool((arms.get("held") or {}).get("board")), arms.get("before") or {}, arms.get("written") or {}
        # Both poses and the eyes of one frame. The body is read back ten times a second, and in a tenth of a second the game throws him
        # by half a metre.
        if not (board or afoot) or not written.get("anchor") or before.get("tick") != written["tick"] or self.rows and self.rows[-1]["tick"] == written["tick"]:
            return board
        axes = {key: vector(written["anchor"][key]) for key in ("right", "up", "back")}
        eyes = vector(written["anchor"]["eyes"])
        fade = self.stage.ask("vr", "status").get("vehicle_fade") or {}
        self.rows.append(dict(what=what, tick=written["tick"], native=places(before, eyes, axes), drawn=places(written, eyes, axes),
                              board_leans=round(math.degrees(math.atan2(-axes["right"][2], math.hypot(*axes["right"][:2])))),
                              gear={key: {k: (fade.get(key) or {}).get(k) for k in ("faded", "light", "inside_deg", "off_cm")} for key in ("backpack", "load")}))
        return board

    def hold(self, what, seconds, trigger, stick):
        stage = self.stage
        self.follow_eyes(self.phase)
        self.phase = what
        stage.sim(f"trigger r {trigger}")
        stage.stick(stick, 0)
        end = stage.clock() + seconds
        while stage.clock() < end:
            self.sample(what)
            stage.pause(.06)

    def leave(self):
        """Off the board in the middle of a bend, looking down, with pictures of the first moments on foot."""
        stage = self.stage
        stage.head(pitch=-45)
        self.hold("before getting off", 1.2, .8, 1)
        stage.press("x", 180)
        end = stage.clock() + 4
        while (board := self.sample("getting off", afoot=True)) and stage.clock() < end:
            stage.pause(.03)
        stage.sim("trigger r 0")
        stage.stick(0, 0)
        for name in ("off-at-once", "off-soon", "off-later") if not board else ():
            stage.look(name)
            self.sample("off", afoot=True)
        stage.head()
        return not board

    def still_eyes(self):
        """In and out of a bend the eyes go with the board or keep their height in the world, and never leave both at once."""
        rows = [row for row in self.eyes if row[0] in ("straight", "left", "right")]
        level = sorted(row[2] for row in rows if row[0] == "straight")
        if len(level) < 20 or len(rows) - len(level) < 60:
            self.stage.unknown(f"only {len(rows)} frames of the eyes, {len(level)} of them straight on")
        steps = [(round(min(abs(b[2] - a[2]), abs(b[3] - a[3])), 1), a, b) for a, b in zip(rows, rows[1:]) if 0 < b[1] - a[1] < 100]
        most, off = max(steps), max(rows, key=lambda row: abs(row[2] - level[len(level) // 2]))
        self.stage.note(eyes_straight_cm=level[len(level) // 2], eyes_worst_step=most, eyes_farthest=off, camera_aside_cm=max(row[4] for row in rows))
        self.stage.expect(most[0] <= 10, f"the eyes make no step in a bend, the largest is {most}")
        self.stage.expect(abs(off[2] - level[len(level) // 2]) <= 15, f"and stay as high over the board as straight on, {level[len(level) // 2]} cm: {off}")

    def verdict(self):
        stage, rows = self.stage, [row for row in self.rows if row["what"] in ("left", "right")]
        self.still_eyes()
        if len(rows) < 20:
            stage.unknown(f"only {len(rows)} samples of the rider in a bend")
        went = {kind: {key: [spread([row[kind][key][axis] for row in rows if key in row[kind]] or [0]) for axis in range(3)]
                       for key in ("shoulders", "hips", "left_foot", "right_foot")} for kind in ("native", "drawn")}
        turned = {kind: spread([row[kind]["faces"] for row in rows]) for kind in ("native", "drawn")}
        stage.note(went_cm=went, turned_deg=turned)
        if went["native"]["hips"][0] < 30:
            stage.unknown(f"the game hardly threw the rider about: {went['native']}")
        stage.expect(went["drawn"]["shoulders"][0] < 30 and went["drawn"]["hips"][0] < .5 * went["native"]["hips"][0],
                     f"the rider stays under his eyes in a bend, he went by {went}")
        stage.expect(turned["drawn"] < 45, f"and his chest keeps its way, it turned by {turned} degrees")
        across = max(rows, key=lambda row: abs(row["drawn"]["trunk"]))
        stage.expect(abs(across["drawn"]["trunk"]) < 25, f"his trunk stands upright in the view, however far the board leans: {across}")
        tipped = max(rows, key=lambda row: abs(row["drawn"]["leans"]))["drawn"]
        stage.expect(abs(tipped["leans"]) < 25, f"nor do his shoulders tip over in the view: {tipped}")
        feet = [math.dist(row["native"][foot], row["drawn"][foot]) for row in rows for foot in ("left_foot", "right_foot") if foot in row["drawn"]]
        stage.expect(max(feet, default=99) < 6, f"with his feet on the board, {max(feet, default=99):.0f} cm off")
