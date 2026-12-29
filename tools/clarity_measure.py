"""Bracket still headset captures with the two DLSS tile sizes, the copy and the tracked camera."""
import json
import math

from picture_pose import uncovered

SIZE = (1536, 1728)
INPUTS = {60: (920, 1040), 65: (992, 1120), 70: (1072, 1208)}


def vector(values):
    return len(values) == 3 and all(type(v) in (int, float) and math.isfinite(v) for v in values)


def positive(value):
    return type(value) is int and value > 0


def projection_profile(status, scale, geometry=None):
    """The effective native inputs and the last successful full headset copy."""
    size, drawn = geometry or (SIZE, INPUTS[scale])
    if (status.get("state") != "eyes" or status.get("first_person") is not True or status.get("panel") is not False
            or status.get("wrist_seen") is not False or status.get("frame_generation") is not False
            or status.get("ofxr_clock") is not False or status.get("render_scale_percent") != scale
            or status.get("sharpness_percent") != 65 or (status.get("eye_width"), status.get("eye_height")) != size):
        return None
    path = status.get("pair_path") or {}
    item = path.get("latest") or {}
    copy = item.get("eye_copy") or {}
    width, height = drawn
    if (item.get("outcome") != "stereo" or item.get("delivery") not in ("fresh", "reused")
            or item.get("native") != "two_eyes" or item.get("pose") != "same_epoch"
            or not positive(item.get("pose_serial")) or not positive(item.get("sent_lease"))
            or item["sent_lease"] != item.get("drawn_lease") or type(item.get("source_epoch")) is not int
            or item["source_epoch"] < 0 or item["source_epoch"] != item.get("submission_epoch")
            or (item.get("dlss_input_left"), item.get("dlss_input_right"), item.get("dlss_input_height")) != (width, width, height)
            or (item.get("dlss_output_left"), item.get("dlss_output_right"), item.get("dlss_output_height")) != (size[0], *size)
            or copy.get("pixel_matched") is not True or copy.get("detail_percent") != 65
            or (copy.get("source_width"), copy.get("source_height")) != size or (copy.get("width"), copy.get("height")) != size
            or copy.get("transfer") not in ("pq_2020", "srgb_hardware", "srgb_shader", "linear")
            or not positive(copy.get("view_format"))):
        return None
    stamp = (path.get("xr_session_generation"), item.get("publication"), path.get("fresh"))
    ipd = status.get("separation_mm")
    if (not all(map(positive, stamp)) or not positive(status.get("sample_tick_ms"))
            or type(ipd) not in (int, float) or not math.isfinite(ipd) or ipd <= 0):
        return None
    return dict(stamp=stamp, serial=item["pose_serial"], lease=item["sent_lease"], epoch=item["source_epoch"],
                transfer=copy["transfer"], format=copy["view_format"], ipd=ipd, detail=copy["detail_percent"])


def observe(stage, scale, geometry=None):
    status = stage.ask("vr", "status")
    profile = projection_profile(status, scale, geometry)
    if profile is None:
        return None
    history = stage.ask("path", "marks", "latest")
    frames, marks = history.get("frames") or [], history.get("marks") or []
    if history.get("recording") is not True or len(frames) != len(marks):
        return None
    for frame, mark in reversed(list(zip(frames, marks))):
        if (len(frame) != 29 or len(mark) != 5 or not positive(mark[0]) or not positive(mark[1])
                or mark[1] != profile["serial"] or not 0 <= status["sample_tick_ms"] - mark[0] <= 120):
            continue
        pose = (mark[2:5], frame[5:8], frame[8:11])
        if not all(map(vector, pose)) or not all(.99 <= math.hypot(*axis) <= 1.01 for axis in pose[1:]):
            return None
        return dict(profile, pose=pose, tick=mark[0])
    return None


class ClaritySeries:
    def __init__(self, stage, geometry=None):
        self.stage = stage
        self.geometry = geometry
        self.reference = None
        self.records = []

    def sample(self, scale):
        return self.stage.until(f"a tracked {scale}% pair with both expected DLSS tiles and a 1:1 copy",
                                lambda: observe(self.stage, scale, self.geometry), 8)

    def compare(self, sample):
        if self.reference is None:
            self.reference = sample
        ref = self.reference
        if (sample["transfer"] != ref["transfer"] or sample["format"] != ref["format"]
                or abs(ref["ipd"] - sample["ipd"]) > .01):
            self.stage.unknown("the color path or eye separation changed")
        # The static probe measures terrain edges. A half-degree pan already moves them several pixels.
        for a, b, tolerance in zip(ref["pose"], sample["pose"], (.01, .001, .001)):
            if math.dist(a, b) > tolerance:
                self.stage.unknown("the camera left the reference view")

    def capture(self, name, scale):
        size, drawn = self.geometry or (SIZE, INPUTS[scale])
        first = self.sample(scale)
        self.stage.pause(2)
        before = self.sample(scale)
        self.compare(before)
        look = self.stage.look(name, full=True)
        after = self.sample(scale)
        self.compare(after)
        for a, b, minimum in ((first, before, 30), (before, after, 1)):
            if (a["stamp"][0] != b["stamp"][0] or a["lease"] != b["lease"] or b["stamp"][1] <= a["stamp"][1]
                    or b["stamp"][2] - a["stamp"][2] < minimum or a["serial"] >= b["serial"]):
                self.stage.unknown("no continuous run of fresh named images around the capture")
        # The compositor can sample a 1536x1728 swapchain into a larger recommended headset image.
        data = json.loads((self.stage.folder / f"{name}.json").read_text(encoding="utf-8"))
        capture = [data.get("width"), data.get("height")]
        views = self.stage.context.get("views") or []
        if (len(views) != 2 or any([v.get("width"), v.get("height")] != capture for v in views)
                or look.numbers.get("size") != capture or not look.lens or not look.rise
                or data.get("capturePoint") != "post_compositor" or not uncovered(data)):
            self.stage.unknown("missing full-size headset picture or projection")
        projections = data.get("submittedProjectionViews") or []
        if len(projections) != 2 or any(v.get("eye") != i or v.get("imageArrayIndex") != i or v.get("layer") != data["layerCount"] - 1
                                        or v.get("imageRect") != [0, 0, *size] for i, v in enumerate(projections)):
            self.stage.unknown("the submitted eye rectangles do not match the stereo copy")
        angles = [a for projection in projections for a in projection.get("fovRadians", [])]
        if (len(angles) != 8 or not all(type(a) in (int, float) and math.isfinite(a) for a in angles)
                or (self.records and max(abs(a-b) for a, b in zip(angles, self.records[0]["angles"])) > .001)):
            self.stage.unknown("the submitted projection changed")
        lenses = (*look.lens, *look.rise)
        if self.records and self.records[0]["lenses"] != lenses:
            self.stage.unknown("the captured lenses changed")
        self.records.append(dict(name=name, scale=scale, input=list(drawn), capture=capture, angles=angles,
                                 lenses=lenses, before=before, after=after))
