"""Out of the parked truck and in again, with what the headset was given at every moment of it (issue #113)."""
import math

from body_measure import camera
from ladder_trial import View
from truck_measure import cross, dot, way_in


def apart(a, b):
    """Degrees between the neutral views of two frames of `path`."""
    return abs(math.degrees(math.atan2(a[14] * b[15] - a[15] * b[14], a[14] * b[14] + a[15] * b[15])))


class TruckWay:
    DARK = 60  # frames: the half second in which the view comes to the truck's front (ds2/cab_turn.h)
    COUNTERS = ("flat_or_fading", "stereo_unique", "heads_guessed", "invalid_projection")
    JUMPS = (0x5CB62224, 0x683BE31A, 0x25DFE2C4)  # the scenes that the game has for a driver who jumps off
    FAST = 6  # metres a second. Above 5 the button that gets off jumps off
    SEEN = ("state", "first_person", "screen_reason", "camera_set", "action", "ride_offer", "outcome")

    def __init__(self, stage):
        self.stage = stage
        self.began = {}
        self.lost = {}
        self.pictures = 0
        self.ready, self.use = (lambda: None), (lambda: stage.press("x", 180))  # what gets in or out: the button, or a hand
        self.yaw = 0

    def by_hand(self):
        self.ready, self.use = self.stretch, self.close

    def stretch(self):
        """An open hand goes out to where he looks. It closes there calmly, as his did in S029."""
        stage, turn = self.stage, math.radians(self.yaw)
        way = -math.sin(turn), -math.cos(turn)
        for far in (.25, .4, .52, .55):
            stage.hands(right=(way[0] * far - way[1] * .15, 1.4, way[1] * far + way[0] * .15, self.yaw, 0, 0))
            stage.pause(.12)
        stage.pause(.5)

    def close(self):
        stage = self.stage
        stage.sim("grip r 1")
        stage.pause(.6)
        stage.sim("grip r 0")
        stage.hands()

    def read(self):
        vr = self.stage.ask("vr", "status")
        driver = (vr.get("vehicle_fade") or {}).get("driver") or {}
        held = self.stage.ask("arms").get("held") or {}
        kept = vr.get("board_return") or {}
        return dict(tick=vr.get("sample_tick_ms"), state=vr.get("state"), first_person=vr.get("first_person"),
                    screen_reason=vr.get("screen_reason"), camera_set=driver.get("camera_set"), action=held.get("action"),
                    ride_offer=vr.get("ride_offer"), outcome=kept.get("outcome"), prompt=vr.get("prompt"),
                    prompt_light=vr.get("prompt_light"), native_prompts=vr.get("native_prompts"),
                    ride_hint_frames=vr.get("ride_hint_frames"), counters={key: vr.get(key) for key in self.COUNTERS})

    @staticmethod
    def on_foot(row):
        return row["action"] == 1 and row["state"] == "eyes" and row["first_person"] is True and row["camera_set"] == 0

    @staticmethod
    def seated(row):
        return row["action"] == 14 and row["state"] == "eyes" and row["first_person"] is True and row["camera_set"] == 182

    def follow(self, label, there, seconds=8, settle=1.2, looks=(.5, 1.4, 2.4)):
        """Gets in or out and writes down every change until `there` has held for a while. Pictures at these seconds after it."""
        stage = self.stage
        self.ready()
        first = self.read()
        rows = [dict(first, after=0)]
        stage.note(**{label: rows})
        self.use()
        began, held, looks = stage.clock(), None, list(looks)
        while stage.clock() - began < seconds:
            now = stage.clock() - began
            row = self.read()
            if any(row[key] != rows[-1][key] for key in self.SEEN):
                rows.append(dict(row, after=round(now, 2)))
            if looks and now >= looks[0]:
                looks.pop(0)
                self.pictures += 1
                stage.look(f"{label}_{self.pictures}")
            held = (held or now) if there(row) else None
            if held and now - held >= settle and not looks:
                break
            stage.pause(.04)
        last = self.read()
        rows.append(dict(last, after=round(stage.clock() - began, 2)))
        self.lost[label] = {key: last["counters"][key] - first["counters"][key] for key in self.COUNTERS}
        vr = stage.ask("vr", "status")
        stage.note(**{label + "_lost": self.lost[label], label + "_native": vr.get("board_entry"),
                      label + "_camera": vr.get("board_return"), label + "_arrived": bool(held)})
        if not held:
            stage.expect(False, f"{label}: the truck is left or taken in both eyes, ended as {({k: last[k] for k in self.SEEN})}")
        return first, last

    def seat(self, name):
        """The eyes of a level look from the driver's root, in its own axes: right, ahead and up, in metres."""
        stage = self.stage
        stage.ask("path", "start")
        stage.pause(.4)
        seen = camera(stage)
        forward, up = seen["frame"][23:26], seen["frame"][26:29]
        seat = [dot(seen["eye"], axis) for axis in (cross(forward, up), forward, up)]
        stage.note(**{name: seat, name + "_native": seen["frame"][2:5], name + "_root": seen["frame"][20:23]})
        return seat, seen["frame"]

    def out(self):
        self.sat, self.ahead = self.seat("seat_before")
        self.start, _ = self.follow("way_out", self.on_foot)
        self.walk()

    def jump(self):
        """Full gas on the way ahead, and off."""
        stage = self.stage
        stage.ask("path", "start")
        stage.pause(.3)
        stage.sim("trigger r 1")
        began, speed = stage.clock(), 0
        at, last = began, camera(stage)["frame"][20:23]
        while speed < self.FAST and at - began < 8:
            stage.pause(.4)
            now, here = stage.clock(), camera(stage)["frame"][20:23]
            speed, at, last = math.dist(last, here) / (now - at), now, here
        stage.note(speed_at_the_jump_mps=round(speed, 1))
        if speed < self.FAST:
            stage.unknown(f"the truck reached only {speed:.1f} m/s, and nobody jumps off one so slow")
        self.view = View(stage)
        self.use = lambda: (stage.press("x", 180), stage.sim("trigger r 0"))
        self.start, _ = self.follow("jump_off", self.on_foot, looks=(.3, .8, 1.4, 2.2))
        self.view.read()

    def jumped(self):
        stage, clip = self.stage, (self.stage.ask("vr", "status").get("board_return") or {}).get("last_clip") or {}
        body = [math.dist(row[3:5], row[6:8]) for row in self.view.rows if row[-1]]
        stage.note(jump_clip=clip, view_jump_m=self.view.jump(), view_off_body_m=round(max(body, default=0), 2), view_turned=self.view.turn())
        if clip.get("clip") not in self.JUMPS:
            stage.unknown(f"the game did not take it for a jump: {clip}")
        lost = self.lost["jump_off"]
        stage.expect(lost["flat_or_fading"] == 0 and lost["stereo_unique"] > 0, f"both eyes all the way off the truck, {lost}")
        stage.expect(max(body, default=9) < 1, f"the eyes stay with his own body, and not with the truck: {max(body, default=9):.2f} m apart at worst")
        stage.expect(self.walked > .2 and abs(self.aside) < 20,
                     f"the stick walks where the head looks after it, {self.walked:.2f} m, {self.aside:.0f} degrees off")

    def walk(self):
        """A step to the side of the door and back: the camera of the feet, not the one of the seat."""
        stage = self.stage
        stage.ask("path", "start")
        stage.pause(.3)
        start = camera(stage)
        for way in (.7, -.7):
            stage.stick(0, way)
            stage.pause(.7)
            stage.stick(0, 0)
            stage.pause(.4)
            if way > 0:
                away = camera(stage)
        went = [b - a for a, b in zip(start["frame"][20:22], away["frame"][20:22])]
        look = start["frame"][14:16]
        self.walked = math.hypot(*went)
        aside = math.degrees(math.atan2(look[0] * went[1] - look[1] * went[0], look[0] * went[0] + look[1] * went[1]))
        stage.note(walking_metres=self.walked, walk_off_look_degrees=aside)
        self.aside = aside

    def at_the_door(self):
        """Turns round until the game offers the truck."""
        stage = self.stage
        tries, door = [], None
        stage.note(at_the_door=tries)
        for push in (1, 0, 1, 0):  # so that the view does not stand to the truck's front already when he gets in
            stage.stick(push, 0, "r")
            stage.pause(.3)
        for yaw in (90, 45, 0, -90, 180, 135, -45, -135):  # which way the truck stands depends on the way out and the stick
            stage.head(yaw=yaw, pitch=-22)
            self.yaw = yaw
            began = stage.clock()
            while stage.clock() - began < 2.6 and not door:
                stage.pause(.1)
                row = self.read()
                door = row if self.on_foot(row) and way_in(self.start, row) else None
            tries.append(dict(row, yaw=yaw, frame=camera(stage)["frame"]))
            if door:
                break
        stage.look("at_the_door")
        if not door:
            stage.unknown("the game does not offer the truck at its door")
        stage.note(way_in_by=way_in(self.start, door))
        self.beside = tries[-1]["frame"]

    def back_in(self):
        stage = self.stage
        self.at_the_door()
        self.follow("way_in", self.seated, seconds=10, looks=(.5, 1.5, 3, 4.6))
        stage.head()
        stage.pause(.6)
        stage.look("seated_again")
        self.sits, self.front = self.seat("seat_after")

    def verdict(self):
        stage = self.stage
        stage.expect(self.walked > .2 and abs(self.aside) < 20,
                     f"the stick walks where the head looks after getting out, {self.walked:.2f} m, {self.aside:.0f} degrees off")
        moved = [round(100 * (b - a), 1) for a, b in zip(self.sat, self.sits)]
        stage.expect(max(map(abs, moved)) < 4, f"he sits where he sat before, cm to the right, ahead and up: {moved}")
        stage.expect(apart(self.ahead, self.front) < 3, f"he looks ahead in the truck again, {apart(self.ahead, self.front):.0f} degrees off")
        turned = apart(self.beside, self.front)
        stage.note(way_in_turned_degrees=turned)
        for label, lost in self.lost.items():
            dark = self.DARK if label == "way_in" and turned > 5 else 0
            stage.expect(lost["flat_or_fading"] <= dark and lost["stereo_unique"] > 0, f"{label}: both eyes all the way, {lost}, {dark} may be dark")
