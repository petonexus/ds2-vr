"""A player at the places of the room in the ship: each has marks at fixed directions, and a choice takes the body to the next one."""
import math

import stage as stages
from fake_player import Panel, Player, rotate, turned
from fake_watch import gap

BUTTONS = {307: "y", 308: "x", 309: "a", 310: "b", 311: "x"}  # of the game's own table; 313 and 320 are on a stick
TERMINAL = 0, 3, 4  # the places where the menu button opens the terminal


def apart(a, b):
    """The angle between two directions, in degrees."""
    return math.degrees(math.acos(max(-1, min(1, sum(x * y for x, y in zip(a, b)) / math.hypot(*a) / math.hypot(*b)))))


class RoomPanel(Panel):
    """The panel with the row of the room, the twentieth, in the first group."""
    ROW, KEY = "setting.19", "room_first_person"

    def __init__(self, player):
        super().__init__(player)
        self.group = 1  # where the player left it, so the row has to be looked for
        self.holds_flat = False

    def items(self):
        found = super().items()
        if self.open and self.tab == "settings" and self.group == 0:
            found |= {f"{self.ROW}.less": [-.25, 1.25, self.PLANE], f"{self.ROW}.more": [.25, 1.25, self.PLANE]}
        return found

    def act(self, name):
        if name.startswith(self.ROW):
            return self.answer(("set", self.KEY, "1" if name.endswith("more") else "0"))
        super().act(name)

    def answer(self, words):
        if words[:2] == ("set", self.KEY):
            if self.player.fault != "deaf":
                # The mod takes no first person while the panel holds the controls (BodyFeed::Hold), only after it.
                self.holds_flat = self.open and (self.holds_flat or not self.player.wanted)
                self.player.wanted = float(words[2]) > 0
            return {"ok": True}
        reply = super().answer(words)
        return reply | {"fit": reply["fit"] | {self.KEY: int(self.player.wanted)}} if "fit" in reply else reply


class RoomPlayer(Player):
    # Place: the eyes over the shoulders in metres, and the marks as (yaw, pitch, action).
    PLACES = {0: (.21, ((-45, 0, 307), (0, 0, 309), (45, -30, 311))), 1: (.25, ((30, 0, 308), (-30, 0, 313))),
              4: (.24, ((0, 0, 320), (30, 0, 310))), 3: (.2, ((0, 0, 309),))}
    # Where each choice leads. The one at 4 opens a page of the game first. None is out of the room, through the door at 3.
    LEADS, WALKS = {(0, 307): 1, (0, 309): 0, (0, 311): 3, (1, 308): 4, (4, 310): 0, (3, 309): None}, 4.0
    EYES, HEIGHT = 1.2, 1.7
    loads, loaded_at = 0, 0  # how long the game's loading screen stands on the way out, and when it goes
    scene = False  # whether a scene of the game stands after it, until A is held for two seconds
    presses_at = None  # whether the choice where the head looks now leads out, for two of them with one button

    def __init__(self, fault="", place=0, talks=False):
        super().__init__()
        self.fault, self.place_now, self.walks_until, self.room_frames, self.pictures = fault, place, 0.0, 0, []
        self.wanted, self.room_pages, self.flat_pictures, self.panel = fault != "off", [], [], RoomPanel(self)
        self.stage.context["scene"] = "private-room"
        self.stage.look.side_effect = self.pictures.append
        self.stage.picture.side_effect = self.flat_pictures.append
        self.menu_at, self.off_wrist, self.asked_at_ring = None, False, 0  # when a page last closed, whether the finger was off the wrist since its last touch, how often it asked
        self.film_after = False  # whether a film from a file follows the scene, which A ends as well
        self.mirror, self.rests, self.hidden = 0, True, True  # the mirror surfaces outside, the switch that holds them back, and whether they are held
        self.far = False  # whether they are too far for the game to draw one
        self.asks = False  # whether the scene waits for an answer in its middle, which A does not give
        self.missed = False  # whether the game has lost the press for the pause of a scene
        self.cost = False  # first person that the panel took with it, as in the build of his session of 26 December
        self.talks, self.talk_at, self.answered = talks, None, 0  # whether the choice 307 is a talk, when it began, the answers given

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not (value := test()):
            if self.time > end:
                raise stages.Failed(f"{what}: not after {seconds} s")
            self.time += .05
        return value

    def mirrored(self):
        """Outside, near a surface: the game draws two views, and the headset's head is not taken."""
        return self.place_now is None and not self.walking() and bool(self.mirror) and not self.far and (not self.hidden or self.fault == "mirror_drawn")

    def flat(self):
        self.panel.holds_flat = self.panel.holds_flat and self.panel.open
        return self.mirrored() or self.cost or self.panel.holds_flat or bool(self.room_pages) or not self.wanted or (self.walking() and self.fault != "walks_in_first_person")

    def presses(self, button, ms=250):
        if self.panel.open:  # its presses are not the game's
            if self.fault == "leaks" and button in ("b", "menu"):
                self.room_pages = [41]
            self.panel.open = self.panel.open and button not in ("b", "menu")
            return
        # A held press is the panel's at a place of the room and on the flat screen, a short one on foot (core::MenuPress).
        if button == "menu" and not self.room_pages and (ms >= 1000) == (self.flat() or self.place_now is not None) and self.fault != "no_panel":
            self.panel.open, self.cost = True, self.fault == "panel_costs"
            return
        if self.room_pages:
            if button in ("b", "menu") and self.fault != "page_stays":
                self.room_pages, self.menu_at = [], self.time
            return
        if button == "menu" and self.fault == "slow_pause" and self.scene and self.loaded_at and not self.missed:
            self.missed = True
            return
        if button == "menu":
            self.room_pages = [2, 16, 28] if self.fault not in ("menu_refused", "no_panel") else []
            return
        if self.scene and self.time < self.loaded_at + 600 and self.loaded_at:
            if button == "a" and ms >= 2000 and self.time > self.loaded_at and self.fault != "scene_stays":
                self.scene = self.asks or (self.film_after and self.scene != "film" and "film")
                self.walks_until = self.time + self.WALKS
            return
        if self.asks_back() and button == "b":
            self.answered, self.talk_at, self.walks_until = self.answered + 1, None, self.time + self.WALKS
            return
        action = self.looked()
        if self.talks and action == 307 and button == "y" and not self.walking():
            self.talk_at = self.time
            return
        if self.walking() or action is None or button != BUTTONS.get(action) or self.fault == "another_button":
            return
        if (self.place_now, action) == (1, 308):
            self.room_pages = [41]
        out = self.presses_at and self.presses_at()
        self.place_now, self.walks_until = None if out else self.LEADS[self.place_now, action], self.time + self.WALKS
        if self.place_now is None and self.loads:
            self.loaded_at = self.time + self.loads
            self.walks_until = self.loaded_at + self.WALKS

    def stick(self, x, y, side="l"):
        """Beside the right ear the right stick is the D-pad, and left is an answer. A skips what comes after it."""
        super().stick(x, y, side)
        if side == "r" and x < -.7 and self.hands[1] and math.dist(self.hands[1][:3], (self.turned[2] + .14, self.head_y - .04, .07)) < .1:
            self.asks = False

    def walking(self):
        return self.talk_at is not None or self.time < self.walks_until or bool(self.scene and self.loaded_at)

    def asks_back(self):
        """In a talk, the game waits for an answer from the sixth second on."""
        return self.talk_at is not None and self.time - self.talk_at > 6

    def place(self, *hands, **named):
        """As core::WristTouch has it, at once: a finger that comes to the left wrist while the head looks there."""
        super().place(*hands, **named)
        if not all(self.hands):
            return
        far = gap(*self.hands)
        self.off_wrist = self.off_wrist or far >= .12
        if far <= .07 and self.off_wrist and (self.fault == "any_touch" or self.sees_wrist(47)) and self.offered() and self.fault != "deaf_ring":
            self.room_pages, self.off_wrist, self.asked_at_ring = [2, 16, 28], False, self.asked_at_ring + 1

    def offered(self):
        return self.place_now in TERMINAL and not self.walking() and not self.flat()

    def sees_wrist(self, most):
        """The back of the left wrist faces the eyes, and the head looks at it to within `most` degrees."""
        left, eyes = self.hands[0], (self.turned[2], self.head_y, 0)
        if not left:
            return False
        turn = turned(*left[3:])
        back, fingers = rotate(turn, (-1, 0, 0)), rotate(turn, (0, -1, 0))
        way = [p + .05 * b - .03 * f - e for p, b, f, e in zip(left, back, fingers, eyes)]
        return apart(rotate(turned(*self.turned[:2]), (0, 0, -1)), way) < most and apart(back, [-c for c in way]) < 35

    def ring(self):
        """What the mod says of it: core::RingLook for the words."""
        offered = self.offered()
        return {"action": 158, "offered": offered, "shows": offered and (self.sees_wrist(35) or self.fault == "words_always"),
                "touches": self.asked_at_ring, "let": False}

    def marks_at(self, place):
        """Each two metres from the eyes, which stand over the world's middle and face +Y."""
        rows = []
        for yaw, pitch, action in self.PLACES[place][1]:
            level = 2 * math.cos(math.radians(pitch))
            rows.append([action, -level * math.sin(math.radians(yaw)), level * math.cos(math.radians(yaw)),
                         self.EYES + 2 * math.sin(math.radians(pitch))])
        return rows

    def looked(self):
        yaw, pitch, _ = self.turned
        if self.fault == "words_never_come" or self.place_now is None:
            return None
        marks = self.PLACES[self.place_now][1]
        if self.fault == "always_the_first":
            return marks[0][2]
        return next((action for at, up, action in marks if abs(at - yaw) <= 10 and abs(up - pitch) <= 10), None)

    def answer(self, *words, patience=20):
        walks = self.walking() or self.place_now is None
        if words == ("scene",):
            return {"ok": True, "states": [19, 33] if self.scene == "film" else [6, 7, 33] if self.scene and self.loaded_at and self.time > self.loaded_at else [33]}
        if words == ("view",):
            return {"ok": True, "last": {"view_count": 2 if self.mirrored() else 1}}
        if words[:2] == ("set", "mirror.rest"):
            self.rests = words[2] == "1"
            if self.shown == "off" or self.rests:  # a pair keeps them held
                self.hidden = self.fault == "switch_stuck" or self.rests
            return {"ok": True}
        if words == ("menu",):
            return {"ok": True, "known": True, "ready": True, "pages": [12] if self.time < self.loaded_at else self.room_pages}
        if words == ("vr", "status"):
            row = super().answer(*words, patience=patience)
            if self.fault == "old_build" or row["state"] == "off":
                return row
            place = None if walks else self.place_now
            looked = None if walks else self.looked()
            flat = self.flat()
            seen = place is not None and not flat
            self.room_frames += seen and self.fault != "not_drawn"
            after = self.menu_at is not None and self.time - self.menu_at
            # The game shows them on the flat screen too. The build of his session of 25 December lost them after the terminal.
            marks = len(self.PLACES[place][1]) if place is not None and not self.room_pages else 2 if self.asks_back() else 0
            if seen and after and self.fault == "names_lost":
                marks = 0
            mirror = {} if self.fault == "mirror_drawn" else {"mirror": {"surfaces": self.mirror, "rests": bool(self.mirror) and self.hidden}}
            return {**row, **mirror, "state": "screen" if flat else "eyes", "first_person": not flat,
                    "native_prompts": int(seen and place in TERMINAL and self.fault == "prompt_stays"), "room": {
                "known": True, "place": place, "shown": seen, "interface": seen and self.fault != "marks_hidden",
                "marks": marks, "marks_read": place is not None, "looked_at": int(seen and looked is not None),
                "action": looked if seen and looked is not None else 156 if self.asks_back() else -1, "frames": self.room_frames,
                "marks_at": self.marks_at(place) if seen else [], "flat": "",
                "losses": int(self.cost or (bool(after) and after > 2 and self.fault == "names_go")), "ring": self.ring()}}
        if words == ("path", "marks", "latest"):
            tick = round(self.time * 1000) + 1
            frame = [0.0] * 29
            frame[4] = self.EYES + .15  # the game's own camera stays above the eyes
            frame[13] = eyes = self.EYES + (.17 if self.fault == "high_head" else 0)  # what the player saw: the head far above
            frame[23:26] = 0.0, 1.0, 0.0  # the body faces +Y, and the view too, but for the build of 26 December after the terminal
            frame[14:17] = (-1.0, 0.0, 0.0) if self.fault == "beside" or (self.menu_at is not None and self.fault == "menu_turns") else (0.0, 1.0, 0.0)
            return {"recording": True, "frames": [frame], "marks": [[tick, 7, 0.0, 0.0, eyes + self.head_y - self.HEIGHT]]}
        if words == ("arms",):
            gap = self.PLACES[self.place_now][0] if self.place_now is not None else .25
            joint = lambda x: {"model": [x, 0.0, self.EYES - gap]}
            return {"last": {"tick": round(self.time * 1000) + 1, "joints": {"left_shoulder": joint(-.18), "right_shoulder": joint(.18)}}}
        return super().answer(*words, patience=patience)
