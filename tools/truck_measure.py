"""Measure the XR pad, native truck and written wrist on separate clocks."""
import math

from body_measure import camera, minus, observe, point, wrist


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def local(stage, frame, world):
    delta = minus(world, point(stage, frame.get("position"), "world origin"))
    return [dot(delta, point(stage, frame.get(axis), axis)) for axis in ("right", "forward", "up")]


def cross(a, b):
    return [a[j] * b[k] - a[k] * b[j] for j, k in ((1, 2), (2, 0), (0, 1))]


def world_point(frame, model):
    forward, up = frame[23:26], frame[26:29]
    basis = (cross(forward, up), forward, up)
    return [origin + dot(model, axes) for origin, axes in zip(frame[20:23], zip(*basis))]


STICK, CAP = (.285, .296, .152), (.004, .020, .152)  # the joint from the driver's root, the cap from it: src/decima/truck_cabin.h


def on_root(frame, place):
    """A place given in the axes of the driver's root, in the world, from a frame of `path` with the body in it."""
    forward, up = frame[23:26], frame[26:29]
    return [root + dot(place, axis) for root, axis in zip(frame[20:23], zip(cross(forward, up), forward, up))]


def before(position, frame, at):
    """A place in the world as the neutral view of a frame sees it from this position: right, ahead and up."""
    forward, up = frame[14:17], frame[17:20]
    return [dot(minus(at, position), axis) for axis in (cross(forward, up), forward, up)]


def way_in(start, row):
    """Who shows at the door how to get in: "mod", "game" or None. The game lists each action that it offers, so while it offers
    the truck a text from its list has it. A text without that offer or off the list is another one. The words need a picture."""
    if row["ride_offer"] != "truck":
        return None
    if row["ride_hint_frames"] > start["ride_hint_frames"]:
        return "mod"
    return "game" if row["prompt"] == "text" and row["prompt_light"] == 1 and row["native_prompts"] else None


def wrist_over_hint(stage, read, door):
    """The mod's own hint at the door gives way to the wrist's monitor and comes back after it."""
    stage.hands(left=(-.30, 1.25, .05, 0, 0, 135))
    lifted = stage.until("the turned wrist monitor", lambda: (r := read("monitor", 1)) and r["wrist_seen"]
                         and r["vital_frames"] > door["vital_frames"] and r, 5)
    stage.pause(.35)
    later = stage.until("the monitor is still visible", lambda: (r := read("lifted", 1)) and r["wrist_seen"] and r, 3)
    stage.expect(later["ride_hint_frames"] == lifted["ride_hint_frames"], "the fallback hint yields to the wrist monitor")
    stage.hands()
    stage.until("the truck hint returns", lambda: (r := read("lowered", 1)) and r["ride_offer"] == "truck"
                and r["ride_hint_frames"] > later["ride_hint_frames"], 4)


class Truck:
    def __init__(self, stage, report):
        self.stage = stage
        self.rows = {}
        self.polls = self.tick = self.joint = 0
        self.parked = None
        stage.note(**{report: self.rows})
        vr = stage.ask("vr", "status")
        route = (vr.get("vehicle_fade") or {}).get("driver") or {}
        menu = stage.ask("menu")
        held = stage.ask("arms").get("held") or {}
        if (stage.context.get("scene") != "vehicle" or route.get("camera_set") != 182 or held.get("action") != 14 or
                not self.ready(vr) or not menu.get("known") or not menu.get("ready") or menu.get("pages") != []):
            stage.broken("requires the local parked truck in clear first-person stereo in vehicle")

    @staticmethod
    def ready(vr):
        return vr.get("state") == "eyes" and vr.get("first_person") is True

    def read(self, name):
        stage = self.stage
        pad = stage.ask("pad", "status")
        native = stage.ask("people", "cabin")
        self.rows.setdefault(name, []).append(dict(pad=pad, native=native))
        if not (pad.get("connected") and pad.get("xr") and pad.get("fresh") and pad.get("polls", 0) > self.polls):
            stage.unknown(f"{name}: no advancing XR pad poll")
        if (native.get("ok") is not True or native.get("camera") != 182 or type(native.get("index")) is not int
                or type(native.get("tick")) is not int or native["tick"] <= self.tick or not native.get("stick")
                or not native.get("truck") or not all(type(native.get(k)) in (float, int) and math.isfinite(native[k])
                for k in ("steering", "angle", "drive", "longitudinal"))):
            stage.unknown(f"{name}: no fresh native truck control and Stick pose")
        if self.tick and self.joint != native["index"]:
            stage.unknown(f"{name}: native Stick joint changed during the test")
        self.polls, self.tick, self.joint = pad["polls"], native["tick"], native["index"]
        return pad, native

    def steering(self, name, sign, limit=.20):
        stage = self.stage
        stage.pause(.37)
        for _ in range(3):
            pad, native = self.read(name)
            stage.expect([pad.get(k) for k in ("ly", "lt", "rt")] == [0, 0, 0], f"{name}: no vertical stick or pedal")
            axis = pad.get("lx")
            stage.expect(type(axis) is int and (axis == 0 if not sign else axis * sign > 12000),
                         f"{name}: expected XR horizontal steering")
            amount, angle = native["steering"], native["angle"]
            stage.expect((abs(amount) < .06 and abs(angle) < .035) if not sign else
                         amount * sign > limit and angle * sign > limit * math.pi / 6,
                         f"{name}: the native driver and the Stick rotation respond in the same direction")
            position = point(stage, native["truck"].get("position"), "truck position")
            if self.parked is None:
                self.parked = position
            stage.expect(abs(native["drive"]) < .06 and math.dist(position, self.parked) < .035,
                         f"{name}: the truck remains parked")
            stage.pause(.055)
        return native

    def reach(self, height, pose):
        self.stage.hands(left=(-.42, height - .5, -.25, 0, 0, 0), right=(*pose, 0, 0, 0))

    def joint_seen(self):
        """The joint of the lever before the eyes, from a single frame: it rides with the driver's root."""
        view = camera(self.stage)
        return before([eye + root for eye, root in zip(view["eye"], view["frame"][20:23])], view["frame"], on_root(view["frame"], STICK))

    def approach(self, height):
        stage = self.stage
        stage.head(y=height, pitch=-32, z=.18)
        pose = (.27, height - .62, -.25)
        for _ in range(3):
            self.reach(height, pose)
            stage.pause(.25)
            arms, current, view = observe(stage, (14, False))
            _, native = self.read("open_approach")
            if abs(native["tick"] - arms["written"]["tick"]) > 80:
                stage.unknown("no native cap sample within 80 ms of the open grip")
            frame = view["frame"]
            palm = world_point(frame, point(stage, current.get("right_grip"), "tracked right palm in player coordinates"))
            cap = point(stage, native.get("handle"), "calibrated handle cap")
            delta = minus(cap, palm)
            distance = math.hypot(*delta)
            self.rows["open_approach"][-1].update(controller=pose, palm_world=palm, palm_distance_m=distance)
            if distance <= .035:
                return pose
            if distance > .32:
                stage.broken("the original right hand is over 32 cm from the parked truck's cap")
            forward, up = frame[14:17], frame[17:20]
            right = cross(forward, up)
            pose = (pose[0] + dot(delta, right), pose[1] + dot(delta, up), pose[2] - dot(delta, forward))
        stage.broken("the open tracked palm could not reach the cap within 3.5 cm")

    def mark(self, name):
        stage = self.stage
        before, current, view = observe(stage, (14, False))
        model = wrist(stage, before, current, "right")
        _, native = self.read(name + "_wrist")
        frame = view["frame"]
        if abs(native["tick"] - before["written"]["tick"]) > 80:
            stage.unknown(f"{name}: no Stick sample within 80 ms of the written wrist")
        world = world_point(frame, model)
        cap = point(stage, native.get("handle"), "calibrated handle cap")
        relative = minus(local(stage, native["truck"], world), local(stage, native["truck"], cap))
        joint = point(stage, native["stick"].get("position"), "lever joint")
        shaft = [side / math.dist(cap, joint) for side in minus(cap, joint)]

        def at_lever(finger):
            under = dot(minus(cap, finger), shaft)
            return dict(under_cap_m=under, shaft_distance_m=math.sqrt(max(0, math.dist(finger, cap) ** 2 - under ** 2)))

        # Where the game's own driver has that hand, before the mod moves it.
        animated = ((before.get("last") or {}).get("fingertips") or {}).get("right") or {}
        finger_points = {}
        fingers = (before["written"].get("fingertips") or {}).get("right") or {}
        for digit in ("thumb", "index", "middle", "ring", "little"):
            readback = fingers.get(digit) or {}
            error = readback.get("difference")
            if type(error) not in (float, int) or not 0 <= error < .005:
                stage.unknown(f"{name}: no consistent written right {digit} joint")
            finger = world_point(frame, point(stage, readback.get("model"), f"written right {digit}"))
            finger_points[digit] = dict(world=finger, **at_lever(finger))
        self.rows[name + "_wrist"][-1].update(wrist_world=world, wrist_in_stick_m=local(stage, native["stick"], world),
                                            wrist_from_cap_m=relative, head=view["head"], wrist_tick=before["written"]["tick"],
                                            fingers=finger_points, animated={
                                                digit: at_lever(world_point(frame, joint["model"])) for digit, joint in animated.items()
                                                if joint and joint.get("model")})
        return relative

    def attached(self, name, grasp):
        self.stage.expect(math.dist(self.mark(name), grasp) < .045, f"{name}: the wrist follows the native cap within 4.5 cm")

    def check_fingers(self):
        nearest, under = {}, {}
        for phase in ("grab", "forward", "back", "left", "right", "centre"):
            fingers = [self.rows[phase + "_wrist"][-1]["fingers"][digit] for digit in ("index", "middle", "ring", "little")]
            nearest[phase] = min(finger["shaft_distance_m"] for finger in fingers)
            under[phase] = sum(finger["under_cap_m"] for finger in fingers) / len(fingers)
        self.stage.note(finger_to_shaft_m=nearest, hand_under_cap_m=under)
        gap = max(nearest.values())
        # The shaft is some 3 cm thick. Allow for the distal joint inside the glove.
        self.stage.expect(gap <= .045, f"a closed finger reaches the shaft of the lever in every held phase (worst {gap:.3f} m)")
        # Where he holds his own hand: 6.6 to 7.5 cm under the cap, with the head of the lever free above the glove.
        self.stage.expect(all(.04 <= depth <= .10 for depth in under.values()), f"the hand closes on the shaft, under the head of the lever: {under}")

    def eye(self, name):
        view = camera(self.stage)
        _, native = self.read(name)
        if abs(native["tick"] - view["tick"]) > 80:
            self.stage.unknown(f"{name}: no camera sample within 80 ms of the truck")
        world = [eye + root for eye, root in zip(view["eye"], view["frame"][20:23])]
        measured = local(self.stage, native["truck"], world)
        # The cab leans over the wheels, and the driver with it. The joint of the lever belongs to the cab that is seen.
        joint = before(world, view["frame"], point(self.stage, native["stick"].get("position"), "lever joint"))
        self.rows[name][-1].update(eye_in_truck_m=measured, lever_from_eye_m=joint, head=view["head"], camera_tick=view["tick"],
                                  path_frame=view["frame"])
        return measured

    def lever(self, name):
        """Where the lever stood before the eyes at that look."""
        return self.rows[name][-1]["lever_from_eye_m"]

    def look_down(self, height, seat):
        """What the driver sees of the body that he wears, at the game's own seat and at the standard one. The pictures say it. The
        second look is the one he looked into his open neck with, on 23 December at 37:59: bent over, his eyes 14 cm lower."""
        stage = self.stage
        stage.note(truck_seat_cm=seat)
        try:
            for cm in (0, -11):
                stage.expect(stage.ask("panel", "set", "truck_seat_cm", str(cm)).get("ok") is True, f"the seat takes {cm} cm")
                stage.head(y=height, pitch=-55)
                stage.pause(.6)
                stage.look(f"down_at_{-cm}")
                stage.head(y=height - .14, z=-.13, pitch=-45)
                stage.pause(.6)
                stage.look(f"bent_at_{-cm}")
        finally:
            stage.ask("panel", "set", "truck_seat_cm", str(seat))
        stage.expect(stage.ask("panel")["fit"]["truck_seat_cm"] == seat, "the trial gives the player's own seat back")

    def recenter(self, name, original, capture=False):
        stage = self.stage
        stage.press("menu")
        stage.pause(2.2)
        panel = stage.until("the seated settings", lambda: (p := stage.ask("panel")).get("open") and p, 4)
        stage.expect(panel.get("height_control") == "truck_seat_cm", "the seated settings show the independent truck height")
        if capture:
            stage.look("truck_settings")
        target = stage.ask("panel", "where", "recenter").get("at")
        stage.expect(bool(target), "the seated settings offer recentering")
        stage.point(target)
        stage.until("the tracked right ray to select recenter", lambda: (p := stage.ask("panel")).get("hovered") == "recenter"
                    and p.get("pointer"), 3)
        stage.sim("trigger r .8")
        stage.pause(.25)
        stage.sim("trigger r 0")
        answer = stage.until("accepted recenter", lambda: (p := stage.ask("panel")).get("recenter_note") in
                             ("Recentered", "Centralizado") and p, 3)
        stage.ask("panel", "close")
        stage.pause(.6)
        measured = self.eye(name)
        self.rows[name][-1]["panel"] = answer
        stage.expect(math.dist(measured, original) < .035, "recenter restores the cab eye within 3.5 cm")
