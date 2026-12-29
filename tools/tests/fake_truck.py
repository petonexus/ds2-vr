"""A truck stand-in with independent pad, driver, chassis and eye observations."""
import math

from fake_player import Player


class TruckPlayer(Player):
    def __init__(self, fault=""):
        super().__init__()
        self.stage.context["scene"] = "vehicle"
        self.panel.fit = {**self.panel.fit, "truck_seat_cm": 4}
        self.stage.neutral_height.side_effect = lambda: self.neutral
        self.driving, self.straps, self.piece = True, False, None
        self.fault, self.grabbing, self.grip_centre = fault, False, None
        self.depth, self.receded, self.speed_native = 0, 0, 0
        self.recenter_aim, self.recenter_hits, self.seat_height = False, 0, self.neutral
        self.ride_hints = 0
        self.grasp_wrist, self.follows = None, (0, 0)  # how far the hand may go without steering, to the right, and until when
        self.flat, self.behind = 0, 0
        self.clip, self.left_at = None, None
        self.stage.point.side_effect = self.aim

    def aim(self, at):
        self.recenter_aim = self.panel.open and at == [0, 1, -.5]

    def simulate(self, *lines):
        super().simulate(*lines)
        if "stick r -1 0" in lines and self.fault != "view_stays":
            self.yaw += 45
        if self.grip_centre is not None and self.fault != "turn_steers" and (way := next((n for n in (-1, 1) if f"stick r {n} 0" in lines), 0)):
            self.follows = -.2 * way, self.time + 1.6
        self.turn()  # the lever sees every movement
        if "grip r 1" in lines and not self.driving and self.fault != "hand_uses_nothing" and self.hand_out():
            self.presses("x")
        if self.recenter_aim and self.panel.open and "trigger r 0" in lines:
            self.recenter_hits += 1
            if self.fault != "recenter_reports_only":
                self.seat_height = self.head_y

    def hand_out(self):
        """The right hand is held out to where the head looks."""
        x, _, z = self.hands[1][:3]
        turn = math.radians(self.turned[0])
        return -x * math.sin(turn) - z * math.cos(turn) > .35

    def presses(self, button, ms=250):
        enter = not self.driving and self.turned[:2] == (90, -22)
        if button == "x" and self.fault == ("flat_way_in" if enter else "flat_way_out"):
            self.flat += 150  # frames of the game's own cut-in on the flat screen
        if button == "x" and self.driving:
            jumps = self.speed_native > 5
            self.clip, self.left_at = 0x5CB62224 if jumps else 0x7ED53E29, self.where[1]
            self.flat += 220 * (jumps and self.fault == "flat_jump")
        super().presses(button, ms)
        if button == "x" and enter:
            self.driving = True
            self.behind = .25 if self.fault == "seat_on_the_games_camera" else 0
            if self.yaw and self.fault != "view_left_at_the_door":
                self.yaw, self.flat = 0, self.flat + 45  # the view comes to the front in the dark

    def bend(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        super().bend(yaw, pitch, roll, x, y, z)
        self.depth = z

    def turn(self):
        thumb = self.held[0][0]
        closed = self.pressed.get(("grip", "r"), 0) > .6
        x = self.hands[1][0]
        if not closed or thumb:
            self.grip_centre = None
            self.grasp_wrist = None
        elif not self.grabbing and not (self.fault == "no_grab_moving" and self.speed_native > 0) and (
                (abs(x + .22 - .27) < .12 if self.fault == "offset_grip" else x < .45) or self.fault == "catch_anywhere"):
            self.grip_centre, self.follows = x, (0 if self.fault == "settling_steers" else -.06, self.time + .8)
        self.grabbing = closed
        if thumb or self.grip_centre is None:
            return thumb
        room, until = self.follows
        if self.time <= until and (gone := x - self.grip_centre) * room > 0:
            gone = math.copysign(min(abs(gone), abs(room)), room)
            self.grip_centre, self.follows = self.grip_centre + gone, (room - gone, until)
        way = min(1, max(0, abs(x - self.grip_centre) - .015) / .165)
        return math.copysign(.278 + .722 * way * (.35 + .65 * way), x - self.grip_centre) if way else 0  # src/xr/hand_steer.h

    def wait(self, seconds):
        super().wait(seconds)
        brake, gas = self.pressed.get(("trigger", "l"), 0), self.pressed.get(("trigger", "r"), 0)
        self.speed_native = (gas * (4 if self.fault == "slow_truck" else 7) - brake * 3) * self.driving
        if self.fault != "no_reverse_travel":
            self.where[1] += self.speed_native * seconds
        if self.fault == "recede" and self.held[0][0] and self.depth < -.1:
            self.receded = min(.12, self.receded + .3 * seconds)

    def answer(self, *words, patience=20):
        tick = round(self.time * 1000) + 1
        lean = .08 * self.turn() if self.fault in ("leaning_cab", "eyes_over_the_wheels") else 0
        if words == ("people", "cabin"):
            axes = dict(right=[1, 0, 0], forward=[0, 1, 0], up=[0, 0, 1])
            turn = self.turn() if self.fault != "native_stuck" else 0
            turn = math.copysign(max(0, abs(turn) - .278) / .722, turn)  # the game's own rest of the stick
            longitudinal = self.speed_native / 40 if self.fault == "native_per_step" else self.speed_native
            return dict(ok=True, camera=182, tick=1 if self.fault == "stale_native" else tick, index=28,
                        truck=dict(position=[*self.where, 0], **axes),
                        stick=dict(position=[.28 + lean, self.where[1] + .24, .14], **axes),
                        handle=[.28, self.where[1] + .26, .29],
                        steering=turn, angle=turn * math.pi / 6, drive=min(0, self.speed_native / 3), longitudinal=longitudinal)
        if words == ("path", "marks", "latest"):
            frame = self.path(self.frame)[-1]
            eye = [self.where[0] + (lean if self.fault == "leaning_cab" else 0), self.where[1] - self.depth - self.receded - self.behind, 1 + self.head_y - self.seat_height]
            return dict(recording=True, frames=[frame], marks=[[tick, frame[0], *eye]])
        if words == ("panel", "where", "recenter"):
            return dict(at=[0, 1, -.5])
        row = super().answer(*words, patience=patience)
        if words[:2] == ("path", "marks") and self.fault == "eyes_ride_on" and not self.driving:
            for frame in row["frames"]:
                frame[12] += 3
        if words == ("arms",):
            x, y, z = self.hands[1][:3]
            horizontal = .22 if self.fault == "offset_grip" else 0
            row["retarget"]["current"]["right_grip"] = [.28 + x - .27 + horizontal, .26 - z - .25, .29 + y - (self.neutral - .62)]
        if words == ("arms",) and self.grip_centre is not None and self.fault != "loose_wrist":
            right = row["retarget"]["current"]["right"]
            self.grasp_wrist = self.grasp_wrist or right["wrist"]
            right["wrist"] = self.grasp_wrist
            row["written"]["joints"]["right_wrist"]["model"] = self.grasp_wrist
            gap = .12 if self.fault == "floating_glove" else .025
            under = 0 if self.fault == "on_the_head" else .07
            for digit in row["written"]["fingertips"]["right"].values():
                digit["model"] = [.28 + gap, .26 - .132 * under, .29 - .991 * under]
        if words == ("vr", "status"):
            stale = self.fault == "seat_camera_on_foot"
            row["vehicle_fade"] = {"driver": {"camera_set": 182 if self.driving or stale else 0}}
            row.update(sample_tick_ms=tick, flat_or_fading=self.flat, stereo_unique=tick, heads_guessed=0, invalid_projection=0)
            row["board_return"] = {**(row.get("board_return") or {}), "last_clip": self.clip and dict(clip=self.clip)}
            offer = not self.driving and self.turned[:2] == (90, -22)
            visible = offer and (not row["wrist_seen"] or self.fault == "hint_over_monitor")
            # The game's own list of actions: the way in, other actions with no way in, or a text that is on no list.
            listed = {"own_prompt": 2 * offer, "other_actions": 3, "stray_text": 0}.get(self.fault)
            self.ride_hints += visible and listed is None
            row.update(ride_offer="truck" if visible and self.fault != "other_actions" else "none", ride_hint_frames=self.ride_hints,
                       native_prompts=listed or 0)
            if self.fault in ("other_actions", "stray_text") or listed:
                row.update(prompt="text", prompt_light=1)
        if words == ("pad", "status"):
            row["lx"] = round(32767 * self.turn())
        if words == ("panel",):
            row["height_control"] = "truck_seat_cm"
            if self.recenter_aim and self.panel.open:
                row.update(hovered="recenter", pointer=[0, 0],
                           recenter_note="Recentered" if self.recenter_hits else "")
        return row
