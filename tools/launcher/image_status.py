"""Present the latest matching stereo transfer reported by the active VR session."""

MAX_AGE_MS = 3000
DLSS = tuple(f"dlss_{direction}_{part}" for direction in ("input", "output") for part in ("left", "right", "height"))
SIZES = ("source_width", "source_height", "width", "height")
TRANSFERS = {"linear", "pq_2020", "srgb_shader", "srgb_hardware"}


def positive(value):
    return type(value) is int and value > 0


def percent(value, minimum):
    return value if type(value) in (int, float) and minimum <= value <= 100 else None


def pico_limit(vr):
    """Only the active session knows why a scale is low. Zero explicitly rules out a PICO limit."""
    limit = vr.get("pico_limit_percent")
    if type(limit) is not int:
        return None
    if limit == 0:
        return 0
    scale = percent(vr.get("eye_percent"), 50)
    # The native scale is a float and can round just above its integer ceiling.
    return limit if 50 <= limit <= 100 and scale is not None and scale <= limit + .0001 else None


def single_input(vr, path, last):
    """A measured primary input, tied to this publication. A reused image keeps its original time."""
    one, room = path.get("measured_single"), vr.get("picture_whole")
    if (not isinstance(one, dict) or path.get("measured_input") is not None or last.get("native") != "one_eye"
            or last.get("pose") != "same_epoch" or one.get("present_qpc") != last["present_qpc"]
            or not positive(one.get("present_qpc")) or not positive(vr.get("views_sent")) or vr["views_sent"] != 1
            or vr.get("one_eye") is not True or vr.get("own_frames") is not True or vr.get("frame_generation") is not False
            or vr.get("picture_form") != "one_eye" or not isinstance(room, dict) or room.get("build_failed") is not False):
        return None
    larger = room.get("on") is True and room.get("refused") is False and room.get("at_chosen_size") is False
    chosen = room.get("on") is False and room.get("refused") is True and room.get("at_chosen_size") is True
    if room.get("asked") is not True or not (larger or chosen):
        return None
    side, width, height = (one.get(key) for key in ("eye", "width", "height"))
    if side not in ("left", "right") or not positive(width) or not positive(height):
        return None
    actual = tuple(last.get("dlss_input_" + key) for key in ("left", "right", "height"))
    expected = (width, 0, height) if side == "left" else (0, width, height)
    if all(type(n) is int for n in actual) and actual == expected:
        return dict(width=width, height=height)
    return None


def review_status(vr, single=None):
    """One recent status outside the menu. It does not date or change any checklist mark."""
    period = vr.get("display_period_ns")
    scale = percent(vr.get("eye_percent"), 50)
    views, own = vr.get("views_sent"), vr.get("own_frames")
    if (vr.get("panel") is not False or vr.get("first_person") is not True or vr.get("frame_generation") is not False
            or type(period) is not int or not 6_600_000 <= period <= 14_300_000 or scale is None
            or type(views) is not int or views not in (1, 2) or type(own) is not bool
            or vr.get("one_eye") is not (views == 1)):
        return None
    result = dict(views=views, hz=round(1e9 / period), scale=scale)
    if not own:
        return dict(result, profile="Native without Framegen", active=views == 2)
    form, whole, detail = (vr.get(k) for k in ("picture_form", "picture_whole", "own_middle"))
    if not isinstance(whole, dict) or not isinstance(detail, str):
        return None
    ready = whole.get("on") is True and whole.get("refused") is False
    if form == "one_eye":
        if single and whole.get("at_chosen_size") is True:
            return dict(result, profile="Performance, no enlargement", active=True)
        active = ready and whole.get("build_failed") is not True and views == 1 and detail.startswith("made: what each eye is shown, ")
        return dict(result, profile="Performance", active=active)
    if form == "whole":
        active = ready and views == 2 and detail.startswith("made: the whole eye, ")
        return dict(result, profile="Quality", active=active)
    if form == "sharp":
        active = whole.get("on") is False and views == 2 and detail == "made"
        return dict(result, profile="Balanced", active=active)
    return None


def image_status(vr, observed_ns):
    """Windows perf_counter_ns and the mod's ticks use the same QPC clock."""
    if not isinstance(vr, dict) or vr.get("ok") is not True or vr.get("state") != "eyes":
        return None
    path, hz = vr.get("pair_path"), vr.get("pair_path_qpc_hz")
    if not isinstance(path, dict) or not positive(path.get("xr_session_generation")) or not positive(hz):
        return None
    last = path.get("latest")
    if not isinstance(last, dict) or last.get("outcome") != "stereo" or last.get("delivery") not in ("fresh", "reused"):
        return None
    ended, ring, publication = (last.get(key) for key in ("end_frame_return_qpc", "id", "publication"))
    if not all(map(positive, (ended, ring, publication))):
        return None
    presented = last.get("present_qpc")
    if not positive(presented) or presented > ended or ended * 1_000_000_000 // hz > observed_ns:
        return None
    age_ns = observed_ns - presented * 1_000_000_000 // hz
    if not 0 <= age_ns <= MAX_AGE_MS * 1_000_000:
        return None
    if ring != last.get("submission_ring_id") or publication != last.get("submission_publication"):
        return None
    copy = last.get("eye_copy")
    if not isinstance(copy, dict) or not all(positive(copy.get(key)) for key in SIZES):
        return None
    transfer, matched, detail = (copy.get(key) for key in ("transfer", "pixel_matched", "detail_percent"))
    if (not isinstance(transfer, str) or transfer not in TRANSFERS or type(matched) is not bool
            or type(detail) not in (int, float) or not 0 <= detail <= 100):
        return None
    result = {"age_ms": age_ns // 1_000_000, "expires_ms": MAX_AGE_MS, "delivery": last["delivery"],
              "render_scale_percent": percent(vr.get("render_scale_percent"), 50),
              "eye_percent": percent(vr.get("eye_percent"), 50),
              "eye_copy": {**{key: copy[key] for key in SIZES}, "transfer": transfer,
                           "pixel_matched": matched, "detail_percent": detail}}
    if limit := pico_limit(vr):
        result["pico_limit_percent"] = limit
    # A profile transition can update the submitted view count before the transfer snapshot catches up.
    one_view = vr.get("views_sent") == 1 or vr.get("one_eye") is True or path.get("measured_single") is not None
    if not one_view and last.get("native") == "two_eyes" and all(positive(last.get(key)) for key in DLSS):
        result.update({key: last[key] for key in DLSS})
    elif single := single_input(vr, path, last):
        result["single_input"] = single
    if review := review_status(vr, result.get("single_input")):
        result["review"] = review
    return result
