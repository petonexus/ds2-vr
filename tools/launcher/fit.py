"""The player's own settings of the VR panel, for the launcher: the same list, ranges and file (fit.json) as src/core/fit.cpp, so that a
session can start with them. tools/tests/test_launcher_fit.py holds the two together."""
import ctypes
import json
import math
import sys

import saves

COMFORT, HANDS, GEAR, PICTURE = range(4)  # the groups of the panel (GroupOf in src/ds2/panel.cpp)
VERSION = 4
LANGUAGE = "ui_language"
RATE_HINTS = (0, 72, 80, 90, 120)  # 0 follows OpenXR. See core::PlayerOptions::SupportsRateHint.
OLD = "sharpness_percent"  # left the menus on 25 December 2026: nothing uses what a file says of it, and nothing writes over it
SCENES_IN_DEPTH = True  # kScenesInDepth of src/core/fit.h. False: every scene is flat, "scene_way" has no row, and the file keeps what it says
HIDDEN = "tips_seen"  # how many tips of the tutorial he has tried, which the mod counts: the VR menu has a button that starts it again
LEARNED = "tips_learned"  # and what he has learned of it, by the names of the tips: only the mod reads or writes that
ALWAYS = 8  # the mod writes the first of them always and the later ones only once changed

# The panel has shorter words. The pixels stand above it on the page.
SCALE_HINT = "50–100% before upscaling, saved per mode. Note the original value and restore it after comparing."

# Key, group, least, most, step, standard, decimals, unit (none: on or off), label, hint. In the order of core::FitKey.
SETTINGS = [dict(zip(("key", "group", "least", "most", "step", "standard", "decimals", "unit", "label", "hint"), row)) for row in (
    ("camera_height_cm", COMFORT, -20, 20, 1, 0, 0, "cm", "Camera height", "Adjust your eye height on foot"),
    ("turn_degrees", COMFORT, 15, 90, 15, 45, 0, "°", "Snap angle", "Degrees per step when Smooth turn is off"),
    ("crouch_depth_cm", COMFORT, 15, 40, 5, 25, 0, "cm", "Crouch depth", "How far to lower your head to crouch"),
    ("vibration_percent", HANDS, 10, 150, 10, 100, 0, "%", "Vibration", "Controller vibration strength"),
    ("subtitle_distance_m", PICTURE, 1, 3, 0.25, 1.75, 2, "m", "Subtitle distance", ""),
    ("subtitle_below_degrees", PICTURE, 0, 35, 5, 15, 0, "°", "Subtitle angle below eye level", ""),
    ("render_scale_percent", PICTURE, 50, 100, 5, 60, 0, "%", "Render scale", SCALE_HINT),
    ("smooth_turn_dps", COMFORT, 0, 180, 15, 0, 0, "°/s", "Smooth turn", "Speed at full tilt. Set to zero for snap turns."),
    ("truck_seat_cm", COMFORT, -30, 30, 1, -11, 0, "cm", "Truck seat", "Adjust your eye height in the truck"),
    ("board_height_cm", COMFORT, -20, 20, 1, 0, 0, "cm", "Board height", "Adjust your eye height on the board"),
    ("auto_reload", GEAR, 0, 1, 1, 0, 0, "", "Automatic reload", "When off, take a magazine from your hip and insert it. Pull the bolt on the rifle."),
    ("immersive_grenades", GEAR, 0, 1, 1, 0, 0, "", "Immersive grenades",
     "Grip to aim, trigger to throw. When on, swing and release Grip."),
    ("wrist_always", HANDS, 0, 1, 1, 1, 0, "", "Wrist always shown", "When off, look at your wrist to see the display."),
    ("motorcycle_seat_cm", COMFORT, -20, 20, 1, -9, 0, "cm", "Motorcycle seat", "Adjust your eye height on the motorcycle"),
    ("gloves_only", HANDS, 0, 1, 1, 0, 0, "", "Gloves only", "Hide your body on foot and on the board. Your hands stay visible."),
    ("magazine_on_b", GEAR, 0, 1, 1, 0, 0, "", "Eject only with B", "When off, an empty magazine drops automatically."),
    ("climb_with_both", HANDS, 0, 1, 1, 0, 0, "", "Two hands on ledges", "Grip a ledge with both hands and pull down. Turn off to use one hand."),
    ("throw_strength_percent", GEAR, 100, 300, 10, 210, 0, "%", "Throw strength", "At 100%, an immersive throw matches your hand speed."),
    ("immersive_climbing", HANDS, 0, 1, 1, 1, 0, "", "Ropes and ladders by hand",
     "Turn off to climb with the stick. When on, the stick still lets you descend ropes and exit at the top of a ladder."),
    ("own_render_scale_percent", PICTURE, 50, 100, 5, 80, 0, "%", "Render scale", SCALE_HINT),
    ("lean_light", HANDS, 0, 1, 1, 0, 0, "", "Show the side that pulls", "A light shows which way the load pulls when you lose balance."),
    ("sooner_hands", HANDS, 0, 1, 1, 0, 0, "", "Sooner hands", "Experimental. Reduces free-hand lag but may make movement less smooth."),
    ("watch_buzz", HANDS, 0, 1, 1, 1, 0, "", "Watch buzzes", "Left controller alerts for messages, calls and danger"),
    ("room_first_person", COMFORT, 0, 1, 1, 1, 0, "", "First person in the room", "When off, the private room appears on a flat screen."),
    ("game_notices", PICTURE, 0, 2, 1, 2, 0, "kind", "Notices in the corner", "Choose which game messages appear at the top left."),
    ("scene_way", COMFORT, 1, 2, 1, 1, 0, "way", "Scenes", "Watch scenes in a 3D window or all around you."),
    ("tips_when", COMFORT, 0, 2, 1, 1, 0, "when", "Tutorial",
     "Until learned hides a tip after 3 successful gestures. It returns after 14 days without that gesture."),
    ("tips", COMFORT, 1, 2, 1, 1, 0, "size", "Tip size", "Tips appear at the bottom left."),
    ("tips_seen", COMFORT, 0, 32, 1, 0, 0, "seen", "Reset tutorials", "Show all tips again until you learn each gesture."),
    ("punch_on_b", HANDS, 0, 1, 1, 0, 0, "", "Punch on B too", "When off, use your hands to punch. B will not throw a punch."),
    ("shoulders_lower_cm", HANDS, 0, 8, 1, 0, 0, "cm", "Lower shoulders", "Lower the shoulders relative to your head."),
    ("breath_pace_percent", HANDS, 0, 60, 10, 30, 0, "%", "Crouch speed while holding breath", "Extra crouch speed while holding your breath"),
    ("run_pace_percent", HANDS, 0, 60, 10, 20, 0, "%", "Run with your arms", "Extra running speed while swinging your arms"),
    ("fps_overlay", PICTURE, 0, 1, 1, 0, 0, "", "Show FPS in VR",
     "Peak is the longest gap between new pairs. Submitted includes generated frames and repeats. Press F6 for OFXR."),
    ("ladder_placement", HANDS, 0, 2, 1, 0, 0, "mode", "Ladder placement", "Aim with your hands, a level right controller or the center of your view."),
    ("aim_weight", GEAR, 0, 1, 1, 0, 0, "", "Light aim damping", "Smooth small movements while aiming long guns. Large turns stay direct."),
    ("board_lean", COMFORT, 0, 1, 1, 0, 0, "", "Lean to steer the board", "Lean your head and torso together to turn. The left stick takes priority."),
    ("vehicle_visor", COMFORT, 0, 1, 1, 1, 0, "", "Full vehicle visor",
     "Hold left Grip by your left ear for the compass and distances. Turn off for a compact view."),
    ("physical_reload", GEAR, 0, 1, 1, 0, 0, "", "Physical magazine insertion",
     "For manual reloads, push the magazine straight up until it clicks, then release. Turn off for assisted insertion."),
)]
BY_KEY = {setting["key"]: setting for setting in SETTINGS}
BY_KEY["game_notices"]["words"] = ["Off", "Important", "All"]  # of Fit::Value, as the next
BY_KEY["scene_way"]["words"] = ["Window", "Around you"]  # of Fit::Value, from the least on
BY_KEY["tips_when"]["words"] = ["Never", "Until learned", "Always"]
BY_KEY["tips"]["words"] = ["Small", "Large"]
BY_KEY["ladder_placement"]["words"] = ["Immersive", "Stabilized", "Head aiming"]
WORDS = {"key": LANGUAGE, "group": PICTURE, "label": "Language", "hint": "VR interface and desktop launcher",
         "words": ["English", "Português (BR)"]}


def is_number(value):
    return type(value) in (int, float) and abs(value) <= sys.float_info.max


def snap(setting, value):
    """The nearest whole number of steps from the least, inside the range, as Snap in src/core/fit.cpp."""
    least, step = setting["least"], setting["step"]
    value = min(max(value, least), setting["most"])
    steps = min(max(math.floor((value - least) / step + 0.5), 0), math.floor((setting["most"] - least) / step + 1e-6))
    return round(least + steps * step, setting["decimals"]) if setting["decimals"] else int(least + steps * step)


def values(kept):
    """Every value the mod would start with from this content of fit.json, brought up from an older version as FromJson does."""
    kept = kept if isinstance(kept, dict) else {}
    found = {key: snap(one, kept[key]) if is_number(kept.get(key)) else one["standard"] for key, one in BY_KEY.items()}
    # Match Fit::FromJson for a Player profile copied into the lab. Old profiles
    # first used 80 as the minimum, even when the file still held a lower value.
    if "player_frames" in kept:
        for key in ("render_scale_percent", "own_render_scale_percent"):
            if kept.get("player_scale_min") != 50 or not is_number(kept.get(key)):
                found[key] = max(80, found[key])
    if found["scene_way"] == 2 and kept["scene_way"] > 2:  # 3 was a way tried in R41: back to the standard one
        found["scene_way"] = BY_KEY["scene_way"]["standard"]
    if kept.get("ladder_placement") not in (0, 1, 2):
        found["ladder_placement"] = BY_KEY["ladder_placement"]["standard"]
    if kept.get("board_lean") != 1:
        found["board_lean"] = 0
    found[HIDDEN] = 0  # up to R41 it was how often he had seen them, and nothing writes it now
    if is_number(kept.get("tips")) and kept["tips"] == 0 and "tips_when" not in kept:  # up to R41 their size had Off as well
        found["tips_when"] = 0
    version = kept["version"] if is_number(kept.get("version")) else 0
    walking = found["camera_height_cm"]

    def put(key, value):
        found[key] = snap(BY_KEY[key], value)
    if kept and version < 2:
        seat = found["truck_seat_cm"]
        put("truck_seat_cm", walking + (min(max(seat, -10), 10) if is_number(kept.get("truck_seat_cm")) else seat))
        put("board_height_cm", walking)
    if version < 3 and walking:
        put("motorcycle_seat_cm", walking)
    if 3 <= version < VERSION and walking:
        put("camera_height_cm", walking - 12)
    return found


def saved_map(sources, profile):
    """Preserve the separate Touch and Index bindings when editing a Player profile."""
    if not isinstance(sources, list) or len(sources) != 13:
        return None
    if not all(type(i) in (int, float) and 0 <= i < 13 + profile and int(i) == i for i in sources):
        return None
    if len(set(sources)) == 13 and set(sources[7:11]) == {7, 8, 9, 10} and set(sources[11:]) == {11, 12}:
        return [int(i) for i in sources]
    return None


def text(found, portuguese, kept):
    """Keep any player fields already present in this lab copy separate from the development launch choices."""
    old, learned = kept.get(OLD), kept.get(LEARNED)
    out = {"version": VERSION}
    for index, one in enumerate(SETTINGS):
        if index < ALWAYS or found[one["key"]] != one["standard"]:
            out[one["key"]] = found[one["key"]]
    for key, last in (("player_quality", 3), ("player_picture", 2), ("player_frames", 3), ("first_steps", 1), ("own_frames", 1),
                      ("vr_controller_compatibility", 1), ("wheel_tutorial", 3), ("menu_button", 2)):
        value = kept.get(key)
        if is_number(value) and 0 <= value <= last and value == int(value):
            out[key] = min(1, int(value)) if key == "player_frames" else int(value)
    for key, allowed in (("triple_72", (0, 1)), ("quad_80", (0, 1)), ("ultra", (0, 1)), ("preferred_hz", RATE_HINTS)):
        value = kept.get(key)
        if type(value) is int and value in allowed:
            out[key] = value
    profile = kept.get("control_profile")
    if type(profile) in (int, float) and profile in (0, 1):
        active = saved_map(kept.get("control_map"), profile)
        if active:
            out.update(control_profile=int(profile), control_map=active)
            if other := saved_map(kept.get("control_other"), 1 - profile):
                out["control_other"] = other
    graphics = kept.get("graphics")
    if isinstance(graphics, list) and len(graphics) == 8 and all(type(n) is int and 0 <= n <= 2 for n in graphics):
        out["graphics"] = graphics
    elif "graphics" in kept:
        out.pop("ultra", None)
    if "player_frames" in out and min(found["render_scale_percent"], found["own_render_scale_percent"]) < 80:
        out["player_scale_min"] = 50
    if is_number(old):
        out[OLD] = old
    if isinstance(learned, dict):
        out[LEARNED] = learned
    reach = kept.get("arm_reach_cm")
    if isinstance(reach, list) and len(reach) == 2 and all(is_number(cm) and 40 <= cm <= 105 and int(cm) == cm for cm in reach):
        out["arm_reach_cm"] = [int(cm) for cm in reach]
    if portuguese:
        out[LANGUAGE] = 1
    return json.dumps(out, indent=2) + "\n"


def listed(kept):
    """What the page shows: each setting with its value."""
    found = values(kept)
    return [{**one, "value": found[one["key"]]} for one in SETTINGS if one["key"] not in (HIDDEN, "breath_pace_percent") and (SCENES_IN_DEPTH or one["key"] != "scene_way")] + [{**WORDS, "value": int(speaks_portuguese(kept))}]


def speaks_portuguese(kept):
    # Match the Player's Windows UI language on first use. A saved profile without this key means English.
    if kept is None:
        try:
            return ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 0x16  # PRIMARYLANGID, LANG_PORTUGUESE
        except (AttributeError, OSError):
            return False
    value = kept.get(LANGUAGE)
    return is_number(value) and value == 1


def change(path, kept, key, value):
    """Keep one new value in the file at `path`, whose content is `kept`. False when it is no value of the list."""
    if not is_number(value) or not isinstance(key, str) or key == "breath_pace_percent" or (key != LANGUAGE and key not in BY_KEY) or (key == "scene_way" and not SCENES_IN_DEPTH):
        return False
    found, portuguese = values(kept), speaks_portuguese(kept)
    if key == LANGUAGE:
        portuguese = value == 1
    else:
        found[key] = snap(BY_KEY[key], value)
    saves.write_atomic(path, text(found, portuguese, kept or {}))
    return True
