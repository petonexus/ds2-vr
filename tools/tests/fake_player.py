"""The fake game that every trial is run against in test_trial: a game that does what a trial hopes."""
import json
import math
import os
import shutil
import struct
import sys
import tempfile
import zlib
import weakref
from collections import Counter
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stage as stages
from fake_weapons import WeaponActions
import fake_wrist
import fake_body


def png(width, height, rgb):
    """A PNG of one colour, RGB, for a trial that reads its pictures."""
    raw = b"".join(b"\x00" + bytes(rgb) * width for _ in range(height))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def multiply(a, b):
    """Quaternions x y z w, as quat_mul of xrsim_math.h."""
    (ax, ay, az, aw), (bx, by, bz, bw) = a, b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def turned(yaw, pitch, roll=0.0):
    """The simulator's quat_from_ypr, in degrees: yaw about +Y (positive to the left), then pitch about +X (positive up), then roll."""
    (cy, sy), (cp, sp), (cr, sr) = ((math.cos(math.radians(a) / 2), math.sin(math.radians(a) / 2)) for a in (yaw, pitch, roll))
    return multiply(multiply((0, sy, 0, cy), (sp, 0, 0, cp)), (0, 0, -sr, cr))


def rotate(q, v):
    """quat_rotate of xrsim_math.h: v + w t + u x t, with t = 2 (u x v)."""
    t = [2 * c for c in cross(q[:3], v)]
    return [a + q[3] * b + c for a, b, c in zip(v, t, cross(q[:3], t))]


class Panel:
    """The panel in the headset as the mod answers for it, kept honest. Its items stand at fixed points of a plane 1 m ahead of the
    head. The right ray is the aim pose's -Z as xr-sim makes it: the grip pose turned by the aim trim, a pitch of -40 degrees unless
    something sets it."""
    PLANE, STEPS, GROUPS = -1.0, (1, 15, 5, 10, 0.25, 5, 5), {3: 1, 4: 3, 5: 3, 6: 3}  # the group of a row, 0 for the others
    FIT = {"camera_height_cm": 0, "turn_degrees": 45, "crouch_depth_cm": 25, "vibration_percent": 100, "subtitle_distance_m": 1.75,
           "subtitle_below_degrees": 15, "render_scale_percent": 60, "sharpness_percent": 0}  # the sharpness is no row

    def __init__(self, player):
        self.player, self.open, self.tab, self.fit, self.frames = player, False, "settings", dict(self.FIT), 0
        self.file, self.data, self.pulled, self.down = None, None, False, ""  # the checklist and where it is kept; the trigger and its item
        self.trim = (-40.0, 0.0)  # pitch and yaw of the aim pose against its grip: the simulator's default
        self.tilt, self.group = 0, 0  # degrees that the ray leans off the aim pose; the group of settings on view, kept while the mod runs
        self.eager = self.both_open = self.stays = self.unwritten = self.on_press = False  # a held press opens it too; a short one opens the menu too; B does not close it; marks stay off the file; a click acts on the press

    def items(self):
        """Every item on view, with its centre in the simulator's space."""
        at = lambda x, y: [x, y, self.PLANE]
        found = {f"tab.{tab}": at(x, 1.95) for tab, x in zip(("settings", "run", "controls"), (-0.3, 0, 0.3))} | {"close": at(0.45, 1.95)} | {f"group.{n}": at(-0.45, 1.75 - 0.1 * n) for n in range(4) if self.tab == "settings"}
        for row in (n for n in range(len(self.fit)) if self.tab == "settings" and self.GROUPS.get(n, 0) == self.group):
            found[f"setting.{row}.less"], found[f"setting.{row}.more"] = at(-0.25, 1.75 - 0.1 * row), at(0.25, 1.75 - 0.1 * row)
        for row in range(len(self.data["items"]) if self.tab == "run" and self.data else 0):
            found[f"check.{row}.ok"], found[f"check.{row}.not_ok"] = at(-0.1, 1.75 - 0.12 * row), at(0.1, 1.75 - 0.12 * row)
        return found if self.open else {}

    def ray(self):
        """Where the right aim pose stands and the way it points, or None for a hand the headset lost."""
        grip = self.player.hands[1]
        pitch, yaw = self.trim
        return grip and (grip[:3], rotate(multiply(turned(*grip[3:]), turned(yaw, pitch + self.tilt)), (0, 0, -1)))

    def hovered(self):
        """The item whose centre the ray passes within 3 cm of, the nearest one, or nothing."""
        best, found, ray = 0.03, "", self.ray()
        for name, point in self.items().items() if ray else ():
            origin, way = ray
            ahead = [p - o for p, o in zip(point, origin)]
            along = sum(a * b for a, b in zip(ahead, way))
            miss = math.dist(ahead, [along * b for b in way])
            best, found = (miss, name) if along > 0 and miss < best else (best, found)
        return found

    def pull(self, amount):
        """The right trigger at this value. A click is a pull and a release over the same item."""
        if amount >= 0.5 and not self.pulled:
            self.pulled, self.down = True, self.hovered()
            if self.on_press and self.down:
                self.act(self.down)
        elif amount < 0.5 and self.pulled:
            self.pulled = False
            if self.down and self.down == self.hovered() and not self.on_press:
                self.act(self.down)

    def act(self, name):
        kind, *which = name.split(".")
        if kind == "close":
            self.open = False
        elif kind in ("tab", "group"):
            setattr(self, kind, which[0] if kind == "tab" else int(which[0]))
        elif kind == "setting":
            key, step = list(self.fit)[int(which[0])], self.STEPS[int(which[0])]
            self.fit[key] = round(self.fit[key] + (step if which[1] == "more" else -step), 2)
        else:
            self.data["items"][int(which[0])]["mark"] = "ok" if which[1] == "ok" else "not ok"
            if not self.unwritten:
                Path(self.file).write_text(json.dumps(self.data), encoding="utf-8")

    def answer(self, words):
        """`panel`, `panel where NAME`, `panel list PATH`, `panel set KEY VALUE` and `panel close`."""
        if words[:1] == ("where",):
            at = self.items().get(words[1])
            return {"ok": True, "at": at} if at else {"ok": False, "why": f"{words[1]} is not on view" if self.open else "the panel is closed"}
        if words[:1] == ("list",):
            try:
                self.file, self.data = words[1], json.loads(Path(words[1]).read_text(encoding="utf-8"))
            except (OSError, ValueError) as why:
                return {"ok": False, "why": str(why)}
            return {"ok": True, "items": len(self.data["items"])}
        if words[:1] == ("set",):
            if words[1] not in self.fit:
                return {"ok": False, "why": f"no fit value {words[1]}"}
            self.fit[words[1]] = float(words[2])
            return {"ok": True, "fit": dict(self.fit)}
        if words[:1] == ("close",):
            self.open = False
            return {"ok": True}
        ray, pointer = self.ray(), None
        if self.open and ray and ray[1][2] < 0:  # where the ray meets the plane
            reach = (self.PLANE - ray[0][2]) / ray[1][2]
            pointer = [round(ray[0][0] + reach * ray[1][0], 3), round(ray[0][1] + reach * ray[1][1], 3)]
        self.frames += 60 * self.open
        return {"ok": True, "open": self.open, "tab": self.tab, "hovered": self.hovered(), "pointer": pointer, "frames": self.frames,
                "fit": dict(self.fit), "list": self.data and {"title": self.data["title"], "items": len(self.data["items"]),
                                                              "marked": sum(bool(item["mark"]) for item in self.data["items"])}}


class Player(WeaponActions):
    """A game that does what a trial hopes, kept honest by the stage's own signatures: a word the stage lacks fails the test."""

    def __init__(self):
        self.hands, self.speed, self.position = (stages.REST["l"], stages.REST["r"]), 0, 0.0
        self.stays = False  # a game left in the look-around of its first person when VR goes off
        self.adrift = False  # a body that no longer turns with the camera after a run
        self.running, self.slow, self.stuck = False, False, False  # the click of the left stick, or the game's own; a headset
        # that walks at half; a scene where nobody walks
        self.turned, self.response = (0, 0, 0), 1  # yaw, pitch and x of the head; how much of it the camera follows
        self.astray = 0  # how far the right hand is drawn from its controller
        self.wrist_error = 0  # the right wrist's distance from the composed local pose
        self.pressed, self.straps = {}, True  # the controls held, and whether there is something on the back
        self.alone = False  # whether a trigger pulled alone holds its own strap
        self.stiff = self.snaps = False  # whether the elbows ignore how the controllers are rolled, or jump to the end of the roll
        self.stage = stage = mock.create_autospec(stages.Stage, instance=True)
        stage.context = {}
        self.riding_board = False
        stage.ready, stage.folder, self.time = "eyes", Path(tempfile.mkdtemp(prefix="trial-")), 0.0  # the evidence folder: a trial may read what it wrote
        weakref.finalize(self, shutil.rmtree, stage.folder, True)
        stage.clock, stage.start, stage.sim_folder = self.clock, None, stage.folder / "run"  # nobody noted where the trial began; no log of the mod
        stage.until.side_effect = self.until
        stage.swap.return_value = 1.5
        stage.look.return_value, stage.look.side_effect = mock.Mock(lens=(1.376, 0.966, 0.966, 1.376), rise=(1.428, 1.428)), fake_body.names()  # the simulator's lenses: 54 and 44 degrees, 55 up and down
        stage.picture.side_effect = self.picture
        stage.broken.side_effect, stage.unknown.side_effect = self.ends(stages.Broken), self.ends(stages.Unknown)
        stage.hands.side_effect = self.place
        stage.point.side_effect = lambda *words, **how: stages.Stage.point(stage, *words, **how)  # the stage's own, on this game's hands
        stage.stick.side_effect = self.stick
        stage.head.side_effect = self.bend
        stage.neutral_height.side_effect = lambda: stages.Stage.neutral_height(stage)
        stage.sim.side_effect = self.simulate
        stage.expect.side_effect = self.expect
        stage.ask.side_effect = self.answer
        stage.press.side_effect = self.presses
        stage.game_menu.side_effect = lambda: self.presses("menu", 1300)
        stage.eyes.side_effect = lambda seconds=30: setattr(self, "shown", "eyes")
        stage.state.side_effect = self.simulator
        stage.pause.side_effect = self.wait
        stage.weapon.side_effect = self.weapon
        self.pairs, self.shown, self.open = 0, "eyes", False  # what VR shows, and whether the game's menu is open
        self.deaf = self.keeps_listener = self.silent = self.lost_shakes = False
        self.strength, self.goes_on, self.applied, self.peaks, self.shaking = 0.06, None, [0, 0], [0.0, 0.0], False  # the strongest feel of each hand since haptics clear
        self.yaw, self.crouched, self.pushed, self.where, self.frame, self.drift = 0, False, (0, 0), [0.0, 0.0], 0, 0  # drift: degrees the walk goes off the view
        self.held, self.waiting, self.at_ear, self.dpad = [(0, 0), (0, 0)], [False, False], [False, False], 0
        self.driving = False
        self.dpad_right_held = False
        self.leaks = self.hasty = self.blind = self.left_only = self.left_pad = False  # sticks still read at the ear, or at once on leaving it; ears not seen; no D-pad at the right one; the walk taken for it at the left one
        self.down, self.upright, self.holds = False, False, False  # the head is down in the room; a mod that never crouches on it, or keeps the view at standing while the game crouches
        self.neutral, self.head_y, self.doubles = 1.7, 1.7, False  # simulator centre, tracked height, and a view lowered twice
        self.hides, self.far, self.wide = False, 0, 0  # a chest that follows the head from 45 degrees; metres the trunk stands too far forward, and the near shoulder too far aside
        self.kept = self.subtitle_frames = self.wrist_frames = self.prompt_frames = self.vital_frames = 0
        self.screen, self.glances = False, False  # orders view; a faulty monitor that only appears with the orders
        self.holding_x = False  # the X button held: the game offers an interaction, and its prompt stands in the view
        self.piece, self.in_hand, self.grabs, self.left_grabs = [0.35, 0.55, 0.4], False, True, True  # free on the ground; None once on the back
        self.back, self.closed_on, self.holder = 1, False, 1  # pieces on the back, whether the hand closed on the one it holds, and which (-1 left, 1 right)
        self.throws, self.fling_on_open, self.swing_steps = True, False, 0
        self.did = {"left": Counter(), "right": Counter()}  # what each hand did with a piece: taken, put_down, stowed
        self.on_y, self.pages = "back", []  # what a tap of A (the game's Y) does beside a free piece: back, hand, menu or nothing; the open menus
        self.wheel, self.system = False, False
        self.backpack = True  # on the back, unless flag 317 says it is off
        self.toggles_pack, self.y_down = True, None  # the left Y held toggles the pack; when it went down
        self.strikes, self.struck, self.strike_for = True, -math.inf, 0.8  # B starts a strike, its time and duration
        self.raises = True  # whether the game raises PICKUP_READY beside a free piece
        self.opens = "stows"  # what the game does with a hand opened behind its shoulder: stows, puts down, strays (the piece stays free) or clings
        self.sinks = self.yanks = self.stands = False  # the view follows the bent camera down; the right wrist leaves its palm
        # during the bend; the body never bends on a tap of A
        self.bent_until = -1.0  # until when a tap of A beside a free piece bends the game's body
        self.panel = Panel(self)
        self.lean, self.calm, self.unseen = 0.0, False, False  # the cargo's pull to the left; a game where the lean does not run, or
        # where no player is found to read it from
        self.drawn, self.draws, self.pulled, self.shots, self.last = False, True, False, 0, None  # the gun: out, drawn by the D-pad, bullets
        self.chosen, self.cycles, self.remembers = 12, True, True
        self.reloading_until = 0.0
        self.magazine_start = None
        self.follows = True  # whether a bullet leaves along the right hand, and not at the camera's reticle
        self.backwards = self.jammed = False  # a barrel that points back out of the hand; a gun that sends no bullet
        self.holsters = True  # whether the D-pad puts the gun away again; a gun left out hides the body from the view path
        self.kick, self.kicking, self.game_felt = [0.0, 0.9], math.inf, [0.06, 0.06]  # how hard a shot kicks each hand, and for how many shots; the game's own
        self.aim_fires = self.aim_counted = False  # strongest ask of its gamepad, as felt; a shot counted while only aiming, once an aim
        self.off_gun, self.unaimed = False, False  # a left hand that stays off the gun under a grip; a left grip that does not aim
        self.grabby = False  # a left grip that takes the gun however far from it
        self.stuck_page = False  # a page that B does not close
        self.off_at = -10.0  # when VR last went off
        self.scans, self.binding, self.manager = 1, "lb", True  # the scans the game has started; the button of the pad that starts one,
        # or None in a game where none does; whether the game has a sensor manager to read
        self.leased = False  # the headset still owns the pad when VR says it is off
        self.layer, self.rate, self.counts = False, 2, True  # a frame-generation layer loaded (None: VR does not say); the frames the headset
        # shows for each pair the game draws; whether the frames with no new pair of their own are counted as repeats
        self.shakes_held = 0  # the shakes held back while a pair is drawn, 30 at each post answer in the pair
        self.jump_qpc = -math.inf  # when the body last left the ground in a jump, on the path's own clock

    @property
    def taken(self):
        return sum(did["taken"] for did in self.did.values())

    @property
    def put_down(self):
        return sum(did["put_down"] for did in self.did.values())

    def clock(self):
        self.time += 0.01
        return self.time

    def place(self, left=stages.REST["l"], right=stages.REST["r"]):
        self.hands = (left, right)
        self.sense()

    def stick(self, x, y, side="l"):
        self.held["lr".index(side)] = (x, y)
        self.sense()

    def bend(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        """The head at y metres. It is down in the room 25 cm under standing, and up again 15 cm under it. At each of those the mod
        presses the crouch button, unless the game is as the head wants it."""
        self.head_y = y
        down = y - self.neutral < -0.25 or (self.down and y - self.neutral <= -0.15)
        if down != self.down and not self.upright:
            self.crouched = down
        self.down, self.turned = down, (yaw, pitch, x)

    def sense(self):
        """What the game reads of the sticks. The right hand within 12 cm of its own ear makes its stick the D-pad, and in a menu the left
        one does too; in the world the left hand at its ear changes nothing. Away from the ears the left one walks, and a push of the right one turns the player by 45 degrees,
        or crouches and stands. A push that began as the other thing is not read until the stick has been let go."""
        self.dpad, used = 0, []
        for hand, (x, y) in enumerate(self.held):
            grip = self.hands[hand]
            sign = -1 if hand == 0 else 1
            ear = grip is not None and not self.blind and sign * grip[0] > 0 and math.dist(grip[:3], (0.14 * sign, 1.66, 0.07)) < 0.12
            ear = ear and bool(hand or self.pages or self.wheel or self.left_pad)
            pad = (ear and not (hand and self.left_only)) or (hand == 0 and self.wheel)
            if math.hypot(x, y) <= 0.3:
                self.waiting[hand] = False
            elif ear != self.at_ear[hand] and not self.hasty:
                self.waiting[hand] = True
            self.at_ear[hand] = ear
            if pad and not self.waiting[hand]:
                self.dpad |= 0 if math.hypot(x, y) < 0.6 else (8 if x > 0 else 4) if abs(x) > abs(y) else 1 if y > 0 else 2
            used.append((0, 0) if ((ear or pad) and not self.leaks) or self.waiting[hand] else (x, y))
        if self.pages == [2, 16, 28] and self.dpad == 4:
            self.wheel = True
        if self.wheel and self.dpad == 1:
            self.system = True
        self.speed = min(1, used[0][1] / 0.85) if used[0][1] > 0 else max(-1, used[0][1] / 0.85)  # the mod's full reach
        (x, y) = used[1]
        self.yaw -= 45 if x > 0.5 >= self.pushed[0] else 0
        self.crouched ^= y < -0.5 <= self.pushed[1]
        self.pushed = (x, y)
        press = bool(self.dpad & 8)
        if press and not self.dpad_right_held and self.looking:
            self.dpad_right()
        self.dpad_right_held = press

    def wait(self, seconds):
        """Time goes by: the menu's shake ends, and the player walks where the head looks."""
        self.time, self.shaking = self.time + seconds, False
        pace = 0 if self.stuck else 3.45 * abs(self.speed) * (1.5 if self.running else 1) * (0.5 if self.slow and self.shown != "off" else 1)
        way, step = math.radians(self.yaw + self.turned[0] + self.drift), pace * seconds
        if self.driving and self.riding_board and not self.stuck:
            step += seconds * 3 * self.pressed.get(("trigger", "r"), 0)
        self.where = [self.where[0] - math.sin(way) * step, self.where[1] + math.cos(way) * step]
        if self.aim_fires and self.drawn and not self.aim_counted and self.pressed.get(("trigger", "l"), 0) >= 0.5:
            self.shots, self.aim_counted = self.shots + 1, True  # a shot counted while only aiming
        self.pull(seconds)

    def pull(self, seconds):
        """The cargo pulls a walking player to the left, which is positive: the lean grows with the walk and eases when standing,
        and the left strap, the one that goes with it, brings it back by its square. The right strap does nothing for it."""
        left = self.pressed.get(("trigger", "l"), 0) >= 0.5
        gain = 0.15 * abs(self.speed) - 0.15 * self.lean - (0.8 * self.lean ** 2 if left else 0)
        self.lean = 0.0 if self.calm else max(0.0, min(1.0, self.lean + gain * seconds))

    def balance(self):
        """What the mod reads of the balance: the lean, and a strap up for as long as its trigger is held."""
        if self.unseen:
            return {"ok": False, "why": "no player on foot with a lean to read"}
        held = lambda side: self.pressed.get(("trigger", side), 0) >= 0.5
        return {"ok": True, "active": not self.calm, "lean": self.lean, "raw": self.lean, "push": 0.0, "gain": 1.0,
                "unstable": self.lean > 0.75, "right_strap": held("r"), "left_strap": held("l"), "right_held": held("r"),
                "left_held": held("l"), "first_person": self.looking}

    def path(self, after):
        """Sixty frames of `path`: the game's camera and the view look where the head does, the neutral view where the stick
        turned, and the eyes stand 1.72 m over the ground, or 1.2 m crouching. The neutral view takes only the crouch the
        physical bend has left. Nothing bobs. For 1.5 s after a tap of A beside a free piece the game's
        camera is bent 0.4 m down, and the view follows it only where `sinks` is set."""
        ahead = lambda degrees: [-math.sin(math.radians(degrees)), math.cos(math.radians(degrees)), 0]
        look = self.yaw + self.turned[0]
        upright = 1.2 if self.crouched else 1.72
        eyes = [*self.where, upright - (0.4 if self.bending else 0)]
        if not self.looking:  # the game's own camera, behind the body
            eyes[:2] = [w - 2.5 * a for w, a in zip(self.where, ahead(look))]
        view = [*self.where, 1.72 if self.holds else eyes[2] if self.sinks and self.bending else upright]
        if self.crouched and not self.doubles and not self.holds:
            view[2] += min(0.52, max(self.neutral - self.head_y, 0))
        self.frame = after + 60
        return [[n, 100 * n, *eyes, *ahead(look), 0, 0, 1, *view, *ahead(self.yaw), 0, 0, 1, *self.where, self.jump(n), *ahead(self.yaw if self.adrift else look), 0, 0, 1]
                for n in range(after + 1, self.frame + 1)]

    def jump(self, n):
        """The body's height at frame n of the path: the ground, or 0.9 m at the top of the second after a click of the right stick in first person."""
        t = (100 * n - self.jump_qpc) / 1000
        return 4 * 0.9 * t * (1 - t) if 0 <= t <= 1 else 0.0

    @property
    def looking(self):
        """The look-around flag of the game's first person: up while the headset shows the world, and down without it."""
        return self.shown != "off" or self.stays

    @property
    def bending(self):
        """Whether a tap of A beside a free piece is bending the game's body, unless that body stands where it is."""
        return not self.stands and self.time < self.bent_until

    def hud(self):
        """Subtitles, offered prompts, and separate wrist and order layers."""
        writing = self.time > 1 and self.shown == "eyes"
        offered = self.shown == "eyes" and self.holding_x
        seen, self.screen = fake_wrist.visible(self)
        self.subtitle_frames += writing
        self.prompt_frames += offered
        self.wrist_frames += seen or self.screen
        self.vital_frames += seen
        return {"hud_copies": self.pairs, "subtitles": "text" if writing else "nothing", "subtitles_light": 1 if writing else 0,
                "subtitle_frames": self.subtitle_frames, "prompt": "text" if offered else "nothing",
                "prompt_light": 1 if offered else 0, "prompt_frames": self.prompt_frames, "wrist_seen": bool(seen),
                "wrist_light": int(seen), "wrist_frames": self.wrist_frames, "vital_frames": self.vital_frames,
                "wrist_monitor": fake_wrist.diagnostics(self)}

    def save(self, name):
        """The whole interface as a picture, saved where the mod may write, while both eyes are drawn."""
        if self.shown != "eyes":
            return {"ok": False, "why": "no interface came while both eyes were drawn"}
        handle, path = tempfile.mkstemp(suffix=f"-{name}.png")  # the trial takes it away
        os.write(handle, b"png")
        os.close(handle)
        return {"ok": True, "path": path, "width": 3440, "height": 1440, "format": 28, "state": 192}

    def people(self):
        """A person stands ahead and to the left, whom the game would fade closer than 0.8 m and the mod keeps in sight."""
        way = math.radians(self.yaw + self.turned[0])
        to = (-1.6 - self.where[0], 3.0 - self.where[1])
        across, ahead = to[0] * math.cos(way) + to[1] * math.sin(way), -to[0] * math.sin(way) + to[1] * math.cos(way)
        self.kept += math.hypot(*to) < 0.8
        return {"ok": True, "in_sight": self.shown == "eyes", "kept": self.kept,
                "nearest": {"m": math.hypot(*to), "left": math.degrees(math.atan2(-across, ahead))}}

    def presses(self, button, ms=250):
        """In the world a short press of the menu button opens the panel, which B closes, and a held one the menu, which shakes the
        gamepad while it opens. In the menu a short press closes it and the pages open in it, as the map. Without VR the
        simulator's controllers do not reach the game."""
        if button == "x" and self.shown == "eyes":
            self.driving = False
        if button == "b" and not self.panel.stays:
            self.panel.open = False
        if button == "b" and self.pages == [2, 16, 28, 19]:
            self.pages.pop()
        if button == "a" and self.wheel:
            self.pages.append(19 if self.system else 6)
            self.wheel = self.system = False
        if button != "menu" or self.shown == "off":
            return
        if self.open == (ms >= 1000) or self.panel.eager:
            self.panel.open = True
            if not self.panel.both_open:
                return
        self.open = not self.open
        self.shown = "screen" if self.open else "eyes"
        self.pages = [2, 16, 28] if self.open else []
        self.wheel = self.system = False
        self.shaking = self.open
        for hand, there in enumerate(self.hands):
            felt = self.shaking and not self.silent and bool(there or self.lost_shakes)
            self.applied[hand] += 9 * felt
            if felt:
                self.peaks[hand] = max(self.peaks[hand], self.strength)

    def simulator(self):
        """What the simulator says of each controller's vibration."""
        shaking = self.shaking and self.shown != "off" or self.shown == self.goes_on
        return {f"haptic{hand}": {"on": shaking, "applied": applied, "peak": peak}
                for hand, applied, peak in zip("LR", self.applied, self.peaks)}

    def picture(self, name, count=1, full=False):
        """Both eyes in one colour, and the left eye a frame later, in the folder a trial reads."""
        if name.startswith("wrist-"):
            return fake_wrist.picture(self)
        if name == "lenses":
            from PIL import Image
            for side, start in (("left", 0), ("right", 11)):
                im = Image.new("L", (64, 64))
                im.putdata([(x + start) % 13 * 16 for _ in range(64) for x in range(64)])
                im.save(self.stage.folder / f"{name}_{side}.png")
            return {"width": 64, "height": 64, "views": [{"fovDeg": dict(l=-54, r=44, u=55, d=-55)},
                                                      {"fovDeg": dict(l=-44, r=54, u=55, d=-55)}]}
        for side in ("left", "right", "next"):
            if side != "next" or count > 1:
                (self.stage.folder / f"{name}_{side}.png").write_bytes(png(64, 64, (40, 80, 40)))
        return {"width": 64, "height": 64, "layerCount": 1}

    def until(self, what, test, seconds):
        """As Stage.until, at once: the fake does what it does on the action before, so what is not true now is the mod's doing."""
        value = test()
        if not value:
            raise stages.Failed(f"{what}: not after {seconds} s")
        return value

    @staticmethod
    def expect(condition, text):
        if not condition:
            raise stages.Failed(text)

    @staticmethod
    def ends(kind):
        def end(why):
            raise kind(why)
        return end

    def simulate(self, *lines):
        for line in lines:
            what, *rest = line.split()
            if line == "input clear":
                self.pressed = {}
                self.magazine_start = None
                self.aim_counted = False
                self.panel.pull(0)
            elif line == "haptics clear":
                self.peaks = [0.0, 0.0]
            elif line.startswith("trigger r pull"):  # the simulator's own click: held for a while, then let go
                self.panel.pull(1), self.panel.pull(0)
            elif what == "hand" and rest[:3] == ["l", "grip", "pose"]:
                self.hands = (tuple(map(float, rest[3:])), self.hands[1])
            elif rest[:3] == ["r", "grip", "pose"] and what == "hand":
                next_hand = tuple(map(float, rest[3:]))
                if self.hands[1] and self.pressed.get(("grip", "r")) and next_hand[2] < self.hands[1][2]:
                    self.swing_steps += 1
                    if not self.in_hand and self.swing_steps == 5:
                        self.tap_b(90)
                self.hands = (self.hands[0], next_hand)
            elif what in ("grip", "trigger", "thumbrest"):
                was, self.pressed[what, rest[0]] = self.pressed.get((what, rest[0]), 0), 1 if rest[1] == "on" else float(rest[1])
                self.swing_steps *= (what, rest[0]) != ("grip", "r") or was > .5  # each closing of the hand begins a new swing
                if (what, rest[0]) == ("grip", "l"):
                    self.magazine_grip(self.pressed[what, "l"])
                elif (what, rest[0]) == ("trigger", "r"):
                    self.panel.pull(self.pressed[what, rest[0]])
                    self.fire(self.pressed[what, "r"])
                elif (what, rest[0]) == ("trigger", "l") and self.pressed[what, rest[0]] < 0.5:
                    self.aim_counted = False
            elif what == "stick":
                self.pressed["thumbrest", rest[0]] = 1
                self.held["lr".index(rest[0])] = (float(rest[1]), float(rest[2]))
                self.sense()
            elif line == "click l down" or line == "click l up":
                self.running = line.endswith("down")
            elif line == "click r down" and self.shown == "eyes":
                self.jump_qpc = 100 * self.frame  # the right stick's click is the game's jump while the eyes show the world
            elif what == "btn" and rest[:2] == ["a", "press"]:
                self.tap_a()
            elif what == "btn" and rest[:2] == ["y", "press"]:
                self.tap_y(float(rest[2]))
            elif line == "btn y down":
                self.y_down = self.time
            elif line == "btn y up":
                self.release_y()
            elif line == "btn x down":  # the game offers an interaction while X is held: its prompt stands in the view
                self.holding_x = True
            elif line == "btn x up":
                self.holding_x = False
            elif what == "btn" and rest[:2] == ["b", "press"]:
                self.tap_b(float(rest[2]))
        self.cargo()  # the game sees the hands every frame, not only when it is asked

    def tap_a(self):
        """A tap of A while the eyes show the world and a free piece lies within a step does what `on_y` says: the piece goes on
        the back (the fake has one piece, so it is gone from the ground), into the right hand, or the cargo menu opens, which is
        page 5. It also bends the game's body for 1.5 s."""
        near = self.cargo()["right"]["nearest"]
        if self.shown != "eyes" or near is None or near > 2:
            return
        self.bent_until = self.time + 1.5
        if self.on_y == "back":
            self.back, self.piece = self.back + 1, None
        elif self.on_y == "hand":
            self.in_hand, self.holder, self.closed_on, self.piece = True, 1, False, self.wrist(self.hands[1], 1)
        elif self.on_y == "menu":
            self.pages = [5]

    def tap_y(self, ms):
        """The left Y as the mod words it while the eyes show the world: let go within 400 ms it is the game's D-pad right, which
        draws the weapon or puts it away; held half a second or longer it is the game's Y, which after two seconds of it takes the
        backpack off, or puts it on. Between the two it does nothing."""
        if self.shown != "eyes":
            return
        if ms >= 500:
            if ms >= 2500 and self.toggles_pack:
                self.backpack = not self.backpack
        elif ms < 400:
            self.dpad_right()

    def tap_b(self, ms):
        if self.shown == "eyes" and self.aiming() and self.shots:
            self.reloading_until = self.time + 0.6
        elif self.shown == "eyes" and ms < 200 and self.strikes and not self.drawn:
            self.struck = self.time

    def release_y(self):
        """The left Y let go after being held 2.5 s or more takes the backpack off, or puts it on if it was off."""
        if self.y_down is not None and self.time - self.y_down >= 2.5 and self.toggles_pack and self.shown == "eyes":
            self.backpack = not self.backpack
        self.y_down = None

    def flags(self, near):
        """The action flags as the game words them, twelve words of 32 bits: SUBJECT_CAMERA (2) while the game looks around in first person,
        and PICKUP_READY (197 right, 198 left) while a free piece lies within a step, 199 while a tap of A bends the body, NO_BACKPACK (317) while the backpack is off, and 24, 26, 114 while a strike goes."""
        up = ([2] if self.looking else []) + ([197, 198] if self.raises and near is not None and near <= 2 else []) + ([199] if self.bending else []) + ([317] if not self.backpack else []) + ([24, 26, 114] if self.time - self.struck < self.strike_for else [])
        words = [0] * 12
        for number in up:
            words[number // 32] |= 1 << number % 32
        return " ".join(f"{word:08x}" for word in words)

    def wrist(self, hand, out):
        """Where the game draws a wrist, crouching half a metre lower, for a grip held at x y z."""
        x, y, z = hand[:3] if hand else (0.17 * out, 1.5, -0.42)
        return [x + (0.03 + (self.astray if out > 0 else 0)) * out, -z, y + (1.7 - self.neutral) - .5 * (self.crouched and not self.down)]

    @staticmethod
    def shoulder(out):
        """Where the game has a shoulder in model space: under the eyes and 20 cm out."""
        return [0.2 * out, 0, 1.4]

    def is_behind(self, wrist, out):
        """Whether a hand is more than 5 cm behind its shoulder and not more than 25 cm below it, as the mod counts it."""
        _, ahead, up = (w - s for w, s in zip(wrist, self.shoulder(out)))
        return ahead < -0.05 and up > -0.25

    def cargo(self):
        """A hand that closes within 30 cm of the free piece takes it and carries it. Where it opens it puts the piece down, or from
        behind its shoulder stows it on the back."""
        palms = {out: self.wrist(self.hands[out > 0], out) for out in (-1, 1)}
        for out, side in ((-1, "left"), (1, "right")):
            grip, trigger = (self.pressed.get((what, side[0]), 0) for what in ("grip", "trigger"))
            gap = math.dist(palms[out], self.piece) if self.piece else math.inf
            mine, did = self.in_hand and self.holder == out, self.did[side]
            if self.piece and not self.in_hand and self.grabs and (out > 0 or self.left_grabs) and grip >= 0.7 and gap <= 0.3:
                self.in_hand, self.holder, self.closed_on = True, out, True
                did["taken"] += 1
            elif mine and grip >= 0.7:
                self.closed_on = True
            elif mine and self.closed_on and grip < 0.4 and trigger < 0.4:
                way = self.opens if self.is_behind(palms[out], out) else "puts down"
                did["put_down" if way == "puts down" else "stowed"] += 1
                if way == "puts down" and (self.fling_on_open or (self.throws and out > 0 and self.swing_steps >= 5)):
                    did["thrown"] += 1
                self.swing_steps = 0
                self.in_hand = way == "clings"
                if way == "stows":
                    self.piece, self.back = None, self.back + 1
        if self.in_hand:
            self.piece = palms[self.holder]
        point, free = lambda p: dict(zip("xyz", p)), self.piece is not None and not self.in_hand
        report = {"ready": True}
        for out, side in ((-1, "left"), (1, "right")):
            did, gap = self.did[side], math.dist(palms[out], self.piece) if free else None
            piece_id = "9007199254740993"  # one piece, kept as a decimal string in the native report
            report[side] = {"nearest_id": piece_id if free else None,
                            "held_id": piece_id if self.in_hand and self.holder == out else None,
                            "taken_id": piece_id if did["taken"] else None, "put_down_id": piece_id if did["put_down"] else None,
                            "taken": did["taken"], "put_down": did["put_down"], "stowed": did["stowed"], "thrown": did["thrown"], "near": free and gap <= 0.3, "nearest": gap,
                            "palm": point(palms[out]), "nearest_at": point(self.piece) if free else None,
                            "held_at": point(self.piece) if self.in_hand and self.holder == out else None,
                            "thrown_id": piece_id if did["thrown"] else None}
        return report

    def arms(self):
        """Two arms whose shoulders lie under the eyes, the way that their elbows hang, and fingers that close by 8 cm."""
        current, tips, joints, own = {}, {}, {}, {}
        cargo = self.cargo()
        both = self.straps and not cargo["right"]["near"] and any(
            all(self.pressed.get((what, side), 0) >= most for side in "lr") for what, most in (("grip", 0.6), ("trigger", 0.5)))
        holding = {}
        for side, hand, out in (("left", self.hands[0], -1), ("right", self.hands[1], 1)):
            held = holding[side] = both or (self.straps and self.alone and self.pressed.get(("trigger", side[0]), 0) >= 0.5) or (
                self.in_hand and self.holder == out)
            wrist, shoulder = self.wrist(hand, out), self.shoulder(out)
            if side == "right" and self.yanks and self.bending:
                wrist = [wrist[0] + 0.3, wrist[1], wrist[2]]
            if side == "left" and self.holds_gun():
                beside = self.wrist(self.hands[1], 1)  # on the gun, 5 cm to the left of the right wrist
                wrist = [beside[0] - 0.05, beside[1], beside[2]]
            to = [(w - s) * k for w, s, k in zip(wrist, shoulder, (out, 1, 1))]
            way = [(0, 0, -1), (0.35, 0, -1) if to[1] > 0 else (0, 0, 0), (1, 0, 0) if to[2] > 0 else (0, -1, 0)]
            side_of = [sum(to[i] ** 2 * way[i][axis] for i in range(3)) / math.hypot(*to) ** 2 for axis in range(3)]
            # A thumb turned inward lifts the elbow and swings it out, as far as the grip's -Z (its thumb) points that way.
            inward = 0 if not hand or self.stiff else out * math.sin(math.radians(hand[3])) * math.cos(math.radians(hand[4]))
            inward = math.copysign(0.94, inward) * (abs(inward) > 0.2) if self.snaps else inward
            side_of = [max(side_of[0] + 0.3 * inward, 0), side_of[1], side_of[2] + 0.2 * inward]
            elbow = [t / 2 + 0.2 * b for t, b in zip(to, side_of)]
            current[side] = hand and {"wrist": wrist, "shoulder": shoulder, "elbow": [s + e * k for s, e, k in zip(shoulder, elbow, (out, 1, 1))]}
            closed = {finger: 0.1 if held else self.pressed.get((what, side[0]), 0) for what, names in (
                ("thumbrest", ["thumb"]), ("trigger", ["index"]), ("grip", ["middle", "ring", "little"])) for finger in names}
            joints[f"{side}_wrist"] = {"model": wrist, "difference": self.wrist_error if out > 0 else 0}
            own[f"{side}_wrist"] = {"model": [*wrist[:2], 1.3 if held else 0.9]}  # the game's own: at the chest on the straps
            tips[side] = {finger: {"model": [wrist[0], wrist[1] + 0.16 - 0.08 * part, wrist[2]], "difference": 0} for finger, part in closed.items()}
        joints.update(self.shoulders())
        animated = {side: {finger: {"model": [w + d for w, d in zip(own[f"{side}_wrist"]["model"], (0, 0.152, 0))]} for finger in tips[side]}
                    for side in tips}
        return fake_body.stamp(self, {"retarget": {"current": current}, "written": {"fingertips": tips, "joints": joints}, "cargo": cargo,
                "last": {"fingertips": animated, "joints": own}, "held": {**holding, "action": 14 if self.driving else 1, "board": self.driving and self.riding_board,
                                                               "cargo_left": self.in_hand and self.holder < 0, "cargo_right": self.in_hand and self.holder > 0, "flags": self.flags(cargo["right"]["nearest"])}})

    def shoulders(self):
        """Each shoulder in the body's axes. A trunk that keeps still under the neck has the near one of a head turned aside and down
        12 cm to the side, 24 below and 21 ahead of the eyes, and both level with them and 19 to the side otherwise. One that
        follows the head from 45 degrees has taken the near one 17 cm aside and 5 ahead."""
        yaw, pitch, _ = self.turned
        eyes, way = self.camera(*self.seen()), math.radians(self.yaw + yaw)
        axes = [(math.cos(way), math.sin(way), 0), (-math.sin(way), math.cos(way), 0), (0, 0, 1)]  # right, ahead, up of the body
        joints = {}
        for side, out in ("left", -1), ("right", 1):
            near = abs(yaw) > 60 and pitch < 0 and out * yaw < 0
            right, up, ahead = (out * (0.17 if self.hides else 0.12 + self.wide), -0.24, 0.05 if self.hides else 0.21) if near else (out * 0.19, -0.37, 0.0)
            point = [e + right * r + up * u + (ahead + self.far) * f for e, r, u, f in zip(eyes["position"], eyes["right"], eyes["up"], eyes["forward"])]
            joints[f"{side}_shoulder"] = {"model": [sum((p - w) * x for p, w, x in zip(point, [*self.where, 0.0], axis)) for axis in axes]}
        return joints

    def answer(self, *words, patience=20):
        if words[0] == "panel":
            return self.panel.answer(words[1:])
        if words[:2] == ("pad", "status"):
            x = self.held[0][0] if self.driving else 0
            if self.driving and not self.riding_board and not x and all(self.hands) and all(self.pressed.get(("grip", side), 0) > 0.6 for side in "lr"):
                x = max(-1, min(1, (self.hands[0][1] - self.hands[1][1]) / 0.24))
            return {"ok": True, "connected": True, "fresh": self.shown != "off", "polls": round(self.time * 60),
                    "buttons": self.dpad | (0x40 if self.running else 0), "lx": round(32767 * x), "ly": round(32767 * self.speed),
                    "lt": round(255 * self.pressed.get(("trigger", "l"), 0)), "rt": round(255 * self.pressed.get(("trigger", "r"), 0)),
                    "rx": 0, "ry": 0, "xr": self.shown != "off" or self.leased}
        if words[0] == "scanner":
            return {"ok": True, "scans": self.scans, "running": False} if self.manager else \
                {"ok": False, "why": "no sensor manager of the game's to read"}
        if words[0] == "pad" and len(words) == 3 and words[1] == self.binding and self.time - self.off_at >= 1:  # the tap that
            self.scans += 1  # scans, once the game has its own camera back after VR
        if words[0] == "pad" and len(words) == 3 and words[1] == "back":  # the map
            self.pages = [*self.pages, 56]
        elif words[0] == "pad" and len(words) == 3 and words[1] == "b" and self.pages and not self.stuck_page:
            self.pages = self.pages[:-1]
        if words[0] == "pad" and len(words) == 3:  # the game's own pad, held for a while: the screen walks
            controls = dict(control.partition("=")[::2] for control in words[1].split("+"))
            self.speed, self.running = int(controls.get("ly", 0)) / 32767, "ls" in controls
            return {"ok": self.shown == "off"}
        if words == ("menu",):
            return {"ok": True, "known": True, "ready": True, "pages": self.pages}
        if words[0] == "gun":
            state = 8 if self.time < self.reloading_until else 4 if self.aiming() else 2
            return {"ok": True, "ready": True, "calls": self.shots, "own": self.shots, "shots": self.shots, "last": self.last,
                    "gun": {"id": self.chosen, "state": state} if self.drawn else None}
        if words[0] == "post":  # the game's mask of post effects: a pair is drawn without seven of them, and lens flares off
            if self.shown == "eyes":
                self.shakes_held += 30
            return {"ok": True, "pair": self.shown == "eyes", "mask": 0xF904 if self.shown == "eyes" else 0x3F96E,
                    "flares": 0 if self.shown == "eyes" else 1, "vignette_option": 1, "motion_blur_option": 0, "flares_option": 1,
                    "shake_hooked": True, "bloom_hooked": True, "shakes_held": self.shakes_held, "dirt_held": 0, "curves_softened": self.shakes_held,
                    "bloom_tiles": self.shakes_held, "bloom_captures": self.shakes_held,
                    "mip_bias": -1.04 if self.shown == "eyes" else -0.3, "mip_extra": -0.7 if self.shown == "eyes" else 0}
        if words[0] == "rumble":
            return {"ok": True, "left": 0.001, "right": 0.001, "left_felt": self.game_felt[0], "right_felt": self.game_felt[1]}
        if words[0] == "listener":
            own = self.camera(170, -17, 0)
            follows = not self.deaf and (self.shown != "off" or self.keeps_listener)
            return {"ok": True, "game": own, "engine": self.camera(*self.seen()) if follows else own}
        if words[0] == "vr":
            self.pairs += 400
            if words[1] == "off" and self.shown != "off":
                self.off_at = self.time
            self.shown = {"off": "off", "on": "screen" if self.open else "eyes"}.get(words[1], self.shown)
            return {"state": self.shown, "first_person": self.shown == "eyes", "pairs": self.pairs, "pairs_per_second": 40, "recording": {"copied": int(self.time * 90)}, "eye_width": 1, "eye_height": 1, "separation_mm": 63,
                    "frames": self.rate * self.pairs, "frames_repeated": (self.rate - 1) * self.pairs * self.counts,
                    **({} if self.layer is None else {"frame_generation": self.layer}), **self.hud(), **self.magazine_draws(), **fake_body.ride(self)}
        if words == ("arms", "drop"):  # the first piece on the back goes into the right hand, which waits for a close and an open
            if self.back and not self.in_hand:
                self.back, self.in_hand, self.holder, self.closed_on, self.piece = self.back - 1, True, 1, False, self.wrist(self.hands[1], 1)
            return {"ok": True}
        if words[0] == "arms":
            return self.arms()
        if words[:2] == ("hud", "save"):
            return self.save(words[2])
        if words[0] == "people":
            return self.people()
        if words[0] == "balance":
            return self.balance()
        if words[:2] == ("path", "marks"):
            return fake_body.path(self, self.frame if words[2] == "latest" else int(words[2]))
        if words[0] == "path":
            return {"ok": True, "count": self.frame + 1} if len(words) == 1 else \
                {"ok": True, "frames": self.path(int(words[1]))} if words[1].isdigit() else {"ok": True}
        if words == ("view", "pair"):
            return {"pulse": {"dlss": True}}
        if words[:2] == ("view", "build"):
            self.position += self.speed
            return {"last": {"input": {"position": [0, 0, self.position]}}}
        if words == ("view",):
            seen = self.camera(*self.seen())
            return {"last": {"record": {"position": seen["position"], "basis": seen}}}
        return {"ok": True}

    def seen(self):
        """The camera with the head in it: around, up, and to the side. The game's own looks 170 degrees around and 17 down."""
        yaw, pitch, side = (self.response * head for head in self.turned)
        return 170 + yaw, -17 + pitch, side

    def camera(self, around, up, side):
        yaw, pitch = math.radians(around), math.radians(up)
        right = (math.sin(yaw), -math.cos(yaw), 0)
        forward = [math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), math.sin(pitch)]
        head, game = self.head_y - self.neutral, -0.52 * self.crouched
        height = 1.72 if self.holds else 1.72 + (head + game if self.doubles else min(head, game) + max(head, 0))
        return {"position": [9 + side * right[0], side * right[1], height], "right": right, "forward": forward,
                "up": [right[1] * forward[2] - right[2] * forward[1], right[2] * forward[0] - right[0] * forward[2], right[0] * forward[1] - right[1] * forward[0]]}


class HalfRatePlayer(Player):
    """A 90 Hz simulator with a new, named pose every second submission."""

    def clock(self):
        return self.time

    def wait(self, seconds):
        self.time += seconds

    def simulator(self):
        return {"head": {"ypr": [60 * (self.time - self.begin) % 360, 0, 0]}}

    def simulate(self, *lines):
        if lines != ("head orbit 60 12000",):
            return super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words == ("path", "start"):
            self.begin = self.time
            return {"ok": True}
        n = round((self.time - getattr(self, "begin", self.time)) * 45)
        if words == ("vr", "status"):
            return dict(pairs=n, frames=2*n, frames_repeated=n, heads_named=n, heads_guessed=0, skipped=0,
                        gpu_retries=0, pair_limit_hz=45, state="eyes", frame_generation=False, ofxr_clock=False,
                        first_person=True, panel=False, eye_width=1536, eye_height=1728)
        if words == ("path",):
            return {"count": n}
        if words[0] == "path" and words[1].isdigit():
            start = int(words[1])
            return {"frames": [[i + 1, i * 1000 / 45] for i in range(start, min(start + 60, n))]}
        return super().answer(*words, patience=patience)
