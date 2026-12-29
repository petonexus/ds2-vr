"""Bound the wait for the first enlarged map in Performance. No photographs, movement or saved settings."""
import os
from contextlib import ExitStack

import gpu_meter
from one_eye_share import whys
from one_eye_steady import copy_only, playable
from picture_forms import LENS


def single_input(vr):
    """Only the current fresh primary call witnesses the size. Take can retain a previous measurement."""
    path = vr.get("pair_path") or {}
    value, last = path.get("measured_single"), path.get("latest") or {}
    if (vr.get("views_sent") != 1 or vr.get("picture_form") != "one_eye" or path.get("measured_input") is not None
            or not isinstance(value, dict) or value.get("eye") not in ("left", "right")
            or not all(type(value.get(k)) is int and value[k] > 0 for k in ("width", "height", "present_qpc"))
            or last.get("delivery") != "fresh" or last.get("outcome") != "stereo"
            or last.get("native") != "one_eye" or last.get("pose") != "same_epoch"
            or last.get("present_qpc") != value["present_qpc"]):
        return None
    left, right = (value["width"], 0) if value["eye"] == "left" else (0, value["width"])
    if (last.get("dlss_input_left"), last.get("dlss_input_right"), last.get("dlss_input_height")) != (left, right, value["height"]):
        return None
    return value


def run(stage):
    scale = os.environ.get("DS2VR_TRIAL_SCALE", "100")
    if stage.context.get("scene") != "slope-2" or scale not in ("80", "100"):
        stage.broken("select slope-2 at 80 or 100 percent")
    copy_only(stage, False)
    rows, result = [], dict(scale=int(scale))
    stage.note(activation=result, activation_samples=rows)
    began, stored = None, None

    def card(margin=0):
        used = gpu_meter.held(stage)
        if not 0 < used < gpu_meter.MOST - margin:
            stage.unknown("missing whole-card sample or insufficient room")
        return used

    def read(label):
        used = card()
        vr = stage.ask("vr", "status")
        ms = round(1000 * (stage.clock() - began)) if began is not None else None
        room, memory = vr.get("picture_whole") or {}, vr.get("game_memory") or {}
        keys = ("sample_tick_ms", "picture_form", "eye_percent", "render_scale_percent", "views_sent", "pairs",
                "one_eye_single", "two_view_pairs", "one_eye_both", "one_eye_why", "one_eye_made", "own_middles",
                "own_middle", "one_eye_skipped", "xr_failures", "frames", "frames_repeated", "stereo_unique",
                "stereo_reused", "present_gaps", "projection_gaps", "own_gaps", "one_eye_larger_anew",
                "own_card_us", "one_eye_card_us", "pair_path_qpc_hz")
        measured = (vr.get("pair_path") or {}).get("measured_input")
        rows.append(dict(phase=label, ms=ms, card_mb=used, room=room, measured_input=measured,
                         measured_single=single_input(vr),
                         **{key: vr.get(key) for key in keys}))
        if (not vr.get("own_frames") or not vr.get("first_person") or vr.get("state") != "eyes" or vr.get("panel")
                or "two_view_pairs" not in vr or "rebuild_mb" not in room or "map_mb" not in room
                or not memory.get("used_mb") or not memory.get("budget_mb") or memory.get("age_ms", 3000) > 2000
                or memory.get("crowded") or memory.get("over_budget")):
            stage.unknown("need first-person stereo, submission counts and a fresh real memory sample")
        if stored is not None and vr.get("render_scale_percent") != stored:
            stage.broken("the stored scale changed")
        if label != "opening":
            stage.expect(vr["eye_percent"] == int(scale), "the requested scale stayed active")
        return vr

    def set_form(value):
        if not stage.ask("set", "picture.form", value).get("ok"):
            stage.broken("could not set or restore the trial form")

    def share(value):
        row = stage.ask("vr", "share", value)
        if not row.get("ok") or row.get("chosen") != (value != "auto"):
            stage.broken("could not hold or release the trial scale")

    with ExitStack() as cleanup:
        cleanup.callback(stage.sim, "fov profile")
        cleanup.callback(stage.neutral)
        stage.neutral()
        stage.sim(*LENS)
        stage.pause(4)
        start = read("opening")
        stored = start.get("render_scale_percent")
        values = stage.ask("get").get("values", {})
        if (start["picture_form"] != "sharp" or start["views_sent"] != 2 or stored is None
                or start["picture_whole"].get("held_by_dlss") or start["picture_whole"].get("held_by_us")
                or stage.ask("vr", "share").get("chosen") is not False or values.get("picture.form") != 4
                or values.get("card.grant") != 0 or values.get("card.others") != 0):
            stage.unknown("start in Balanced with no scale, memory or DLSS override")
        card(400)
        cleanup.callback(share, "auto")
        share(scale)
        for _ in range(14):
            stage.pause(.25)
            baseline = read("balanced")
        if baseline["views_sent"] != 2 or baseline["own_middle"] != "made":
            stage.unknown("the original picture did not settle")
        card(1600)
        cleanup.callback(set_form, "4")
        before, first = baseline, None
        began = stage.clock()
        set_form("2")
        result["request_ms"] = round(1000 * (stage.clock() - began))
        while stage.clock() - began < 16:
            stage.pause(.09)
            now = read("wait" if first is None else "steady")
            ms, room = rows[-1]["ms"], now["picture_whole"]
            if now["picture_form"] != "one_eye":
                stage.expect(first is None, "the choice did not revert")
                continue
            stage.expect(room["needs_mb"] == room["map_mb"] + room["rebuild_mb"], "each allocation is charged once")
            if room["on"] and not room["refused"]:
                result.setdefault("admitted_ms", ms)
            if first is None:
                if ("admitted_ms" in result and room["on"] and not room["refused"] and now["views_sent"] == 1
                        and now["one_eye_single"] > before["one_eye_single"] and now["one_eye_made"] > before["one_eye_made"]
                        and now["own_middles"] > before["own_middles"] and now["own_middle"] == "made: what each eye is shown, 2688 x 3024"):
                    first = now
                    result.update(first_map_ms=ms, last_incomplete_ms=rows[-2]["ms"] or 0, wait_reasons=whys(baseline, first))
                else:
                    before = now
                    continue
            playable(stage, now, scale)
            stage.expect(now["views_sent"] == 1 and
                         all(now[k] == first[k] for k in ("two_view_pairs", "one_eye_both", "one_eye_skipped", "xr_failures")) and
                         all(room[k] == first["picture_whole"][k] for k in ("begun", "ended_full")),
                         "no second view, missed reconstruction or restart after activation")
            if ms - result["first_map_ms"] >= 1200 and not room["rebuild_mb"]:
                break
        else:
            stage.expect(False, "no sustained single view with its enlarged map and settled reserve in 16 seconds")
        single = now["one_eye_single"] - first["one_eye_single"]
        result.update(steady_ms=ms - result["first_map_ms"], single=single, both=now["two_view_pairs"] - first["two_view_pairs"])
        # Reuse the snapshots already read. HitchLog keeps the session's 16 largest gaps.
        # Preserve the baseline and tick window so earlier stalls cannot count against this switch.
        repeats = [v.get("frames_repeated") for v in (baseline, now)]
        result.update(before_hitches=baseline.get("hitches"), active_hitches=now.get("hitches"),
                      before_tick=baseline.get("sample_tick_ms"), active_tick=now.get("sample_tick_ms"),
                      repeat_delta=repeats[1] - repeats[0] if all(type(n) is int for n in repeats) else None,
                      observed_px=rows[-1]["measured_input"], observed_single=rows[-1]["measured_single"])
        stage.expect(single >= 25 and min(now[k] - first[k] for k in ("pairs", "one_eye_made", "own_middles")) >= 25,
                     "fresh pairs, maps and views in a full second")
        set_form("4")
        for _ in range(20):
            stage.pause(.1)
            last = read("released")
            if last["picture_form"] == "sharp" and last["views_sent"] == 2 and last["own_middle"] == "made":
                break
        else:
            stage.expect(False, "Balanced did not return")
        stage.expect(not last["picture_whole"]["rebuild_mb"] and not last["picture_whole"]["prepare_eye"],
                     "no reconstruction reserve remains")
        result.update(peak_card_mb=max(row["card_mb"] for row in rows), returned_to=last["picture_form"])
