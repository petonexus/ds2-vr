// The player's fit: its ranges, its steps, how it is shown, and how it comes back from a file.
#include "core/fit.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string>

namespace {

void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "fit: %s\n", what.c_str());
    std::exit(1);
}

using core::FitKey;

constexpr std::size_t kCount = static_cast<std::size_t>(FitKey::Count);
constexpr float kInf = std::numeric_limits<float>::infinity();

FitKey Key(std::size_t i) { return static_cast<FitKey>(i); }

void Ranges() {
    struct Row {
        FitKey key;
        const char *name, *label, *unit, *hint;
        float least, most, step, standard;
        int decimals;
    };
    const Row rows[] = {
        {FitKey::CameraHeight, "camera_height_cm", "Camera height", "cm", "Adjust your eye height on foot", -20, 20, 1, 0, 0},
        {FitKey::TurnDegrees, "turn_degrees", "Snap angle", "°", "Degrees per step when Smooth turn is off", 15, 90, 15, 45, 0},
        {FitKey::CrouchDepth, "crouch_depth_cm", "Crouch depth", "cm", "How far to lower your head to crouch", 15, 40, 5, 25, 0},
        {FitKey::Vibration, "vibration_percent", "Vibration", "%", "Controller vibration strength", 10, 150, 10, 100, 0},
        {FitKey::SubtitleDistance, "subtitle_distance_m", "Subtitle distance", "m", "", 1, 3, 0.25f, 1.75f, 2},
        {FitKey::SubtitleBelow, "subtitle_below_degrees", "Subtitle angle below eye level", "°", "", 0, 35, 5, 15, 0},
        {FitKey::Sharpness, "sharpness_percent", "Sharpness", "%", "Fine detail in the headset", 0, 100, 5, 0, 0},
        {FitKey::RenderScale, "render_scale_percent", "Render scale", "%", "Render resolution per eye before upscaling.", 50, 100, 5, 60, 0},
        {FitKey::SmoothTurn, "smooth_turn_dps", "Smooth turn", "°/s", "Speed at full tilt. Set to zero for snap turns.", 0, 180, 15, 0, 0},
        {FitKey::TruckSeat, "truck_seat_cm", "Truck seat", "cm", "Adjust your eye height in the truck", -30, 30, 1, -11, 0},
        {FitKey::BoardHeight, "board_height_cm", "Board height", "cm", "Adjust your eye height on the board", -20, 20, 1, 0, 0},
        {FitKey::AutoReload, "auto_reload", "Automatic reload", "", "When off, take a magazine from your hip and insert it. Pull the bolt on the rifle.", 0, 1, 1, 0, 0},
        {FitKey::ImmersiveGrenades, "immersive_grenades", "Immersive grenades", "",
         "Grip to aim, trigger to throw. When on, swing and release Grip.", 0, 1, 1, 0, 0},
        {FitKey::WristAlways, "wrist_always", "Wrist always shown", "", "When off, look at your wrist to see the display.", 0, 1, 1, 1, 0},
        {FitKey::MotorcycleSeat, "motorcycle_seat_cm", "Motorcycle seat", "cm", "Adjust your eye height on the motorcycle",
         -20, 20, 1, -9, 0},
        {FitKey::GlovesOnly, "gloves_only", "Gloves only", "", "Hide your body on foot and on the board. Your hands stay visible.", 0, 1, 1, 0, 0},
        {FitKey::MagazineOnB, "magazine_on_b", "Eject only with B", "", "When off, an empty magazine drops automatically.", 0, 1, 1, 0, 0},
        {FitKey::ClimbWithBoth, "climb_with_both", "Two hands on ledges", "", "Grip a ledge with both hands and pull down. Turn off to use one hand.", 0, 1, 1, 0, 0},
        {FitKey::ThrowStrength, "throw_strength_percent", "Throw strength", "%", "At 100%, an immersive throw matches your hand speed.",
         100, 300, 10, 210, 0},
        {FitKey::ImmersiveClimbing, "immersive_climbing", "Ropes and ladders by hand", "",
         "Turn off to climb with the stick. When on, the stick still lets you descend ropes and exit at the top of a ladder.", 0, 1, 1, 1, 0},
        {FitKey::OwnRenderScale, "own_render_scale_percent", "Render scale", "%", "Render resolution per eye before upscaling.", 50, 100, 5, 80, 0},
        {FitKey::LeanLight, "lean_light", "Show the side that pulls", "", "A light shows which way the load pulls when you lose balance.", 0, 1, 1, 0, 0},
        {FitKey::SoonerHands, "sooner_hands", "Sooner hands", "", "Experimental. Reduces free-hand lag but may make movement less smooth.", 0, 1, 1, 0, 0},
        {FitKey::WatchBuzz, "watch_buzz", "Watch buzzes", "", "Left controller alerts for messages, calls and danger", 0, 1, 1, 1, 0},
        {FitKey::RoomEyes, "room_first_person", "First person in the room", "", "When off, the private room appears on a flat screen.", 0, 1, 1, 1, 0},
        {FitKey::GameNotices, "game_notices", "Notices in the corner", "kind", "Choose which game messages appear at the top left.", 0, 2, 1, 2, 0},
        {FitKey::SceneWay, "scene_way", "Scenes", "way", "Watch scenes in a 3D window or all around you.", 1, 2, 1, 1, 0},
        {FitKey::TipsWhen, "tips_when", "Tutorial", "when", "Until learned hides a tip after 3 successful gestures. It returns after 14 days without that gesture.", 0, 2, 1, 1, 0},
        {FitKey::Tips, "tips", "Tip size", "size", "Tips appear at the bottom left.", 1, 2, 1, 1, 0},
        {FitKey::TipsSeen, "tips_seen", "Reset tutorials", "seen", "Show all tips again until you learn each gesture.", 0, 32, 1, 0, 0},
        {FitKey::PunchOnB, "punch_on_b", "Punch on B too", "", "When off, use your hands to punch. B will not throw a punch.", 0, 1, 1, 0, 0},
        {FitKey::ShouldersLower, "shoulders_lower_cm", "Lower shoulders", "cm", "Lower the shoulders relative to your head.", 0, 8, 1, 0, 0},
        {FitKey::BreathPace, "breath_pace_percent", "Crouch speed while holding breath", "%", "Extra crouch speed while holding your breath", 0, 60, 10, 30, 0},
        {FitKey::RunPace, "run_pace_percent", "Run with your arms", "%", "Extra running speed while swinging your arms", 0, 60, 10, 20, 0},
        {FitKey::FpsOverlay, "fps_overlay", "Show FPS in VR", "", "Peak is the longest gap between new pairs. Submitted includes generated frames and repeats. Press F6 for OFXR.", 0, 1, 1, 0, 0},
        {FitKey::LadderPlacement, "ladder_placement", "Ladder placement", "mode", "Aim with your hands, a level right controller or the center of your view.", 0, 2, 1, 0, 0},
        {FitKey::AimWeight, "aim_weight", "Light aim damping", "", "Smooth small movements while aiming long guns. Large turns stay direct.", 0, 1, 1, 0, 0},
        {FitKey::BoardLean, "board_lean", "Lean to steer the board", "", "Lean your head and torso together to turn. The left stick takes priority.", 0, 1, 1, 0, 0},
        {FitKey::VehicleVisor, "vehicle_visor", "Full vehicle visor", "", "Hold left Grip by your left ear for the compass and distances. Turn off for a compact view.", 0, 1, 1, 1, 0},
        {FitKey::PhysicalReload, "physical_reload", "Physical magazine insertion", "", "For manual reloads, push the magazine straight up until it clicks, then release. Turn off for assisted insertion.", 0, 1, 1, 0, 0},
    };
    Check(std::size(rows) == kCount, "a row for each key");
    const core::Fit standard;
    for (const auto& row : rows) {
        const auto& range = core::RangeOf(row.key);
        Check(range.key == row.name && range.label == row.label && range.unit == row.unit && range.hint == row.hint,
              std::string("key, label, unit or hint changed for ") + row.name);
        Check(range.least == row.least && range.most == row.most && range.step == row.step && range.standard == row.standard &&
                  range.decimals == row.decimals,
              "its numbers");
        Check(standard.Get(row.key) == row.standard, "a new fit is at the standard");
        Check(std::fmod(range.standard - range.least, range.step) == 0 && std::fmod(range.most - range.least, range.step) == 0,
              "the standard and the most are whole steps from the least");
    }
}

void Showing() {
    core::Fit fit;
    const auto compact = core::Fit::FromJson(R"({"version":4,"vehicle_visor":0})");
    Check(fit.On(FitKey::VehicleVisor) && fit.Json().find("vehicle_visor") == std::string::npos, "the full visor needs no profile change");
    Check(compact && !compact->On(FitKey::VehicleVisor) && compact->Json().find("\"vehicle_visor\": 0") != std::string::npos,
          "the compact vehicle compass survives a profile save");
    Check(fit.Value(FitKey::LadderPlacement) == "Immersive" && fit.Step(FitKey::LadderPlacement, 1) &&
              fit.Value(FitKey::LadderPlacement) == "Stabilized" && fit.Step(FitKey::LadderPlacement, 1) &&
              fit.Value(FitKey::LadderPlacement) == "Head aiming" && !fit.Step(FitKey::LadderPlacement, 1),
          "ladder placement has three modes with immersive first");
    const auto unknown = core::Fit::FromJson(R"({"version":4,"ladder_placement":7})");
    Check(unknown && unknown->Get(FitKey::LadderPlacement) == 0, "unknown modes keep immersive controls");
    for (const char* profile : {R"({})", R"({"board_lean":2})", R"({"board_lean":0.8})", R"({"board_lean":true})"}) {
        const auto saved = core::Fit::FromJson(profile);
        Check(saved && !saved->On(FitKey::BoardLean), "only explicit opt-in can enable lean steering");
    }
    Check(fit.Value(FitKey::TurnDegrees) == "45°" && fit.Value(FitKey::SubtitleDistance) == "1.75 m" &&
              fit.Value(FitKey::Vibration) == "100 %" && fit.Value(FitKey::CameraHeight) == "0 cm" &&
              fit.Value(FitKey::CrouchDepth) == "25 cm" && fit.Value(FitKey::Sharpness) == "0 %",
          "a number with its unit, the degree sign touching it");
    fit.Set(FitKey::CameraHeight, -7);
    fit.Set(FitKey::SubtitleDistance, 3);
    Check(fit.Value(FitKey::CameraHeight) == "-7 cm" && fit.Value(FitKey::SubtitleDistance) == "3.00 m", "a minus sign, and the decimals of the range");
    Check(fit.Value(FitKey::SmoothTurn) == "Off" && fit.Step(FitKey::SmoothTurn, 6) &&
              fit.Value(FitKey::SmoothTurn) == "90°/s", "smooth turn is opt-in, expressed in degrees per second");
    Check(fit.Value(FitKey::SceneWay) == "Window" && fit.Step(FitKey::SceneWay, 1) && fit.Value(FitKey::SceneWay) == "Around you" &&
              !fit.Step(FitKey::SceneWay, 1) && fit.Value(FitKey::SceneWay) == "Around you" &&
              fit.Step(FitKey::SceneWay, -2) && fit.Value(FitKey::SceneWay) == "Window", "the ways to see a scene go by their names, and none is flat");
    Check(fit.Value(FitKey::Tips) == "Small" && fit.Step(FitKey::Tips, 1) && fit.Value(FitKey::Tips) == "Large" && fit.Step(FitKey::Tips, -2) &&
              fit.Value(FitKey::Tips) == "Small", "the tips are small or large");
    Check(fit.Value(FitKey::TipsWhen) == "Until learned" && fit.Step(FitKey::TipsWhen, 1) && fit.Value(FitKey::TipsWhen) == "Always" &&
              fit.Step(FitKey::TipsWhen, -2) && fit.Value(FitKey::TipsWhen) == "Never", "and come until he has learned them, always or never");
    Check(fit.Value(FitKey::GameNotices) == "All" && fit.Step(FitKey::GameNotices, -1) && fit.Value(FitKey::GameNotices) == "Important" &&
              fit.Step(FitKey::GameNotices, -1) && fit.Value(FitKey::GameNotices) == "Off", "and so does which notices are shown");
}

void Setting() {
    core::Fit fit;
    Check(!fit.Set(FitKey::CameraHeight, 0), "the value it has is no change");
    Check(fit.Set(FitKey::CameraHeight, 5) && fit.Get(FitKey::CameraHeight) == 5 && fit.Get(FitKey::TurnDegrees) == 45, "one change, and only that one");
    Check(fit.Set(FitKey::CameraHeight, 99) && fit.Get(FitKey::CameraHeight) == 20 && !fit.Set(FitKey::CameraHeight, 20), "above the range is its most");
    Check(fit.Set(FitKey::CameraHeight, -99) && fit.Get(FitKey::CameraHeight) == -20, "below it, its least");
    Check(fit.Set(FitKey::CameraHeight, kInf) && fit.Get(FitKey::CameraHeight) == 20 && fit.Set(FitKey::CameraHeight, -kInf) && fit.Get(FitKey::CameraHeight) == -20,
          "so is infinity");
    Check(!fit.Set(FitKey::CameraHeight, std::nanf("")) && fit.Get(FitKey::CameraHeight) == -20, "not a number changes nothing");
    Check(fit.Set(FitKey::CrouchDepth, 99) && fit.Get(FitKey::CrouchDepth) == 40 && fit.Set(FitKey::CrouchDepth, 0) && fit.Get(FitKey::CrouchDepth) == 15,
          "the crouch trigger stays between 15 and 40 cm, independently of how far the player bends");
    fit.Set(FitKey::CrouchDepth, 42);
    Check(fit.Get(FitKey::CrouchDepth) == 40, "in steps of 5 cm");

    fit.Set(FitKey::TurnDegrees, 50);
    Check(fit.Get(FitKey::TurnDegrees) == 45, "between steps, the nearest");
    fit.Set(FitKey::TurnDegrees, 53);
    Check(fit.Get(FitKey::TurnDegrees) == 60, "either way");
    fit.Set(FitKey::SubtitleDistance, 1.9f);
    Check(fit.Get(FitKey::SubtitleDistance) == 2, "also with a fraction of a metre");
    fit.Set(FitKey::SubtitleDistance, 1.8f);
    Check(fit.Get(FitKey::SubtitleDistance) == 1.75f, "and the other way");
    fit.Set(FitKey::Vibration, 144);
    Check(fit.Get(FitKey::Vibration) == 140, "the last step before the most");
    fit.Set(FitKey::Sharpness, 62);
    Check(fit.Get(FitKey::Sharpness) == 60, "the sharpness is in steps of 5");
    Check(fit.Set(FitKey::Sharpness, 0) && fit.Get(FitKey::Sharpness) == 0 && fit.Set(FitKey::Sharpness, 400) && fit.Get(FitKey::Sharpness) == 100,
          "sharpness can be zero at any size");
    Check(fit.Get(FitKey::RenderScale)==60 && fit.Set(FitKey::RenderScale,0) && fit.Get(FitKey::RenderScale)==50 &&
          fit.Set(FitKey::RenderScale,105) && fit.Get(FitKey::RenderScale)==100 && fit.Get(FitKey::Sharpness)==100,
          "DLSS still takes half through full while the transfer strength stays the same");
}

void Stepping() {
    core::Fit fit;
    Check(fit.Step(FitKey::Vibration, 1) && fit.Get(FitKey::Vibration) == 110 && fit.Step(FitKey::Vibration, -2) && fit.Get(FitKey::Vibration) == 90,
          "a step of the range, up or down");
    Check(!fit.Step(FitKey::Vibration, 0), "no steps is no change");
    Check(fit.Step(FitKey::Vibration, 1000000) && fit.Get(FitKey::Vibration) == 150 && !fit.Step(FitKey::Vibration, 1), "it stops at the most");
    Check(fit.Step(FitKey::Vibration, -1000000) && fit.Get(FitKey::Vibration) == 10 && !fit.Step(FitKey::Vibration, -1), "and at the least");
    Check(fit.Step(FitKey::SubtitleBelow, 3) && fit.Get(FitKey::SubtitleBelow) == 30 && fit.Step(FitKey::SubtitleBelow, 2) && fit.Get(FitKey::SubtitleBelow) == 35,
          "a step past the most lands on it");
    // Walk every range from end to end: each stop is the least plus whole steps, with no drift that adds up.
    for (std::size_t i = 0; i < kCount; ++i) {
        if (Key(i) == FitKey::TipsSeen) continue;  // a count of what he has learned, see Learning
        const auto& range = core::RangeOf(Key(i));
        core::Fit walker;
        walker.Step(Key(i), -1000000);
        const int stops = static_cast<int>(std::lround((range.most - range.least) / range.step));
        for (int stop = 0; stop <= stops; ++stop, walker.Step(Key(i), 1))
            Check(walker.Get(Key(i)) == static_cast<float>(range.least + stop * static_cast<double>(range.step)), "the stops of a range are exact");
        Check(walker.Get(Key(i)) == range.most, "and the last is the most");
    }
}

void Writing() {
    const core::Fit standard;
    Check(standard.Json() ==
              "{\n  \"version\": 4,\n  \"camera_height_cm\": 0,\n  \"turn_degrees\": 45,\n  \"crouch_depth_cm\": 25,\n  \"vibration_percent\": 100,\n"
              "  \"subtitle_distance_m\": 1.75,\n  \"subtitle_below_degrees\": 15,\n  \"render_scale_percent\": 60,\n"
              "  \"smooth_turn_dps\": 0\n}\n",
          "one key to a line");
    Check(core::Fit::FromJson(standard.Json()) == standard, "the standard comes back");

    core::Fit fit;
    // The first is for the lab, and the second a count of what stands by name: neither is written.
    const auto written = [](std::size_t i) { return Key(i) != FitKey::Sharpness && Key(i) != FitKey::TipsSeen; };
    for (std::size_t i = 0; i < kCount; ++i) if (written(i)) fit.Step(Key(i), static_cast<int>(i) % 2 ? -3 : 2);
    Check(!(fit == standard), "a fit that differs from the standard");
    Check(core::Fit::FromJson(fit.Json()) == fit, "comes back whole");
    for (std::size_t i = 0; i < kCount; ++i) {
        if (!written(i)) continue;
        core::Fit low, high;
        low.Step(Key(i), -1000000);
        high.Step(Key(i), 1000000);
        Check(core::Fit::FromJson(low.Json()) == low && core::Fit::FromJson(high.Json()) == high, "from the least to the most of each");
    }
}

// What he has learned of the tutorial goes along with his settings.
void Learning() {
    core::Fit fit;
    Check(core::RangeOf(FitKey::TipsSeen).most == static_cast<float>(core::TipMemory::kRoom), "the count has room for every tip");
    Check(fit.Json().find("tips") == std::string::npos && fit.Get(FitKey::TipsSeen) == 0, "nobody has learned anything yet");
    core::TipMemory learned;
    learned.Note(5, 20813);
    Check(fit.SetTips(learned) && !fit.SetTips(learned) && fit.Get(FitKey::TipsSeen) == 2 && fit.tips() == learned, "two gestures that worked");
    Check(fit.Json().find("\"tips_learned\": {\"Map MapBoth\": [1, 20813], \"Gun RightGrip\": [1, 20813]}") != std::string::npos, "stand in his file by name");
    Check(core::Fit::FromJson(fit.Json()) == fit, "and come back");
    Check(!fit.Set(FitKey::TipsSeen, 3) && fit.tips() == learned, "the count itself is no setting");
    Check(fit.Set(FitKey::TipsSeen, 0) && fit.tips() == core::TipMemory{} && !fit.Set(FitKey::TipsSeen, 0), "but 0 forgets it all");
    Check(fit.Set(FitKey::TipsSeen, 32) && fit.tips().Knows(0, 65535), "and the most of it knows it all for good, for a trial");
    // Up to R41 the tips had a size of 0 for off, and two bits for how often he had seen those of each thing.
    const auto his = core::Fit::FromJson(R"({"version": 4, "tips": 2, "tips_seen": 1857051})");
    Check(his && his->Get(FitKey::TipsWhen) == 1 && his->Get(FitKey::Tips) == 2 && his->Get(FitKey::TipsSeen) == 0, "to have seen a tip is not to have learned it");
    const auto off = core::Fit::FromJson(R"({"version": 4, "tips": 0})");
    Check(off && off->Get(FitKey::TipsWhen) == 0 && off->Get(FitKey::Tips) == 1 && core::Fit::FromJson(off->Json()) == off, "who had turned them off has none");
    for (const char* text : {R"({"version": 4, "tips_learned": 7})", R"({"version": 4, "tips_learned": {"Gun Sword": [3, 9], "Gun RightGrip": [3], "Gun Magazine": ["3", 9], "Gun HoldGun": [-1, 9]}})"})
        Check(core::Fit::FromJson(text) == core::Fit{}, "what is no tip of this build is left out");
}

void Reading() {
    const core::Fit standard;
    const auto prior = core::Fit::FromJson(R"({"camera_height_cm":2,"render_scale_percent":60})");
    Check(prior && prior->Get(FitKey::TruckSeat) == -9 && prior->Get(FitKey::BoardHeight) == 2 &&
          prior->Get(FitKey::MotorcycleSeat) == 2, "legacy height applies independently to each ride after migration");
    auto motorcycle = core::Fit::FromJson(R"({"version":2,"camera_height_cm":8,"truck_seat_cm":-3,"board_height_cm":-5})");
    Check(motorcycle && motorcycle->Get(FitKey::MotorcycleSeat) == 8 && motorcycle->Get(FitKey::TruckSeat) == -3 &&
          motorcycle->Get(FitKey::BoardHeight) == -5, "a saved motorcycle height initially matches its former walking offset");
    motorcycle->Set(FitKey::MotorcycleSeat, 0);
    Check(core::Fit::FromJson(motorcycle->Json()) == motorcycle, "a neutral motorcycle fit stays independent of walking");
    auto adjusted = *prior;
    adjusted.Step(FitKey::TruckSeat, -5);
    Check(adjusted.Value(FitKey::TruckSeat) == "-14 cm" && adjusted.Get(FitKey::CameraHeight) == 2 &&
          core::Fit::FromJson(adjusted.Json()) == adjusted, "the seat persists independently of the player's camera height");
    for (const float seat : {0.f, -11.f, -12.f}) {
        adjusted.Set(FitKey::TruckSeat, seat);
        const auto again = core::Fit::FromJson(adjusted.Json());
        Check((adjusted.Json().find("truck_seat_cm") == std::string::npos) == (seat == -11) && again == adjusted && again->Get(FitKey::TruckSeat) == seat,
              "the seat that he saved stays, the old zero too, with a nonzero walking height");
    }
    // His file of 2026-12-22, and one from before the truck had a seat of its own.
    const auto tested = core::Fit::FromJson(R"({"version": 4, "camera_height_cm": 8, "truck_seat_cm": -11, "board_height_cm": 2, "motorcycle_seat_cm": 2})");
    Check(tested && tested->Get(FitKey::TruckSeat) == -11 && core::Fit::FromJson(tested->Json()) == tested, "the seat of his test is the standard one");
    Check(core::Fit::FromJson(R"({"truck_seat_cm": 0})")->Get(FitKey::TruckSeat) == 0 && core::Fit::FromJson(R"({"version": 4, "camera_height_cm": 5})")->Get(FitKey::TruckSeat) == -11,
          "a zero that is written is his, and a seat that nobody touched is the standard one");
    // The seat of the motorcycle that he found on 23 December 2026 is the standard one, and one that he set stays.
    const auto rider = core::Fit::FromJson(R"({"version": 4, "camera_height_cm": 5})");
    Check(rider && rider->Get(FitKey::MotorcycleSeat) == -9 && rider->Json().find("motorcycle_seat_cm") == std::string::npos,
          "a motorcycle seat that nobody touched is the standard one");
    Check(core::Fit::FromJson(R"({"version": 2, "truck_seat_cm": -3})")->Get(FitKey::MotorcycleSeat) == -9, "in an old file without any height too");
    for (const float seat : {0.f, 2.f, -9.f}) {
        auto own = *rider;
        own.Set(FitKey::MotorcycleSeat, seat);
        Check(core::Fit::FromJson(own.Json())->Get(FitKey::MotorcycleSeat) == seat, "a motorcycle seat that he set is his, the old zero too");
    }
    core::Fit choices;
    Check(!choices.On(FitKey::AutoReload) && choices.On(FitKey::WristAlways) && choices.Value(FitKey::AutoReload) == "Off" &&
              choices.Value(FitKey::WristAlways) == "On", "reload stays manual and the wrist stays shown until the player chooses");
    choices.Step(FitKey::AutoReload, 1);
    choices.Step(FitKey::WristAlways, -1);
    const auto kept = core::Fit::FromJson(choices.Json());
    Check(kept && *kept == choices && !choices.Step(FitKey::AutoReload, 1), "a choice survives the file and has two values only");
    // His file of 2026-12-23, from before three of its values became the standard, and a player who had chosen the standards of before.
    const auto his_own = core::Fit::FromJson(R"({"version": 4, "sharpness_percent": 50, "throw_strength_percent": 220, "immersive_climbing": 1, "own_render_scale_percent": 80})");
    Check(his_own && his_own->Get(FitKey::ThrowStrength) == 220 && his_own->On(FitKey::ImmersiveClimbing) &&
              his_own->Get(FitKey::OwnRenderScale) == 80 && core::Fit::FromJson(his_own->Json()) == his_own, "what he saved stays as it is");
    const auto before = core::Fit::FromJson(R"({"version": 4, "sharpness_percent": 65, "throw_strength_percent": 180, "immersive_climbing": 0, "own_render_scale_percent": 85})");
    Check(before && before->Get(FitKey::ThrowStrength) == 180 && !before->On(FitKey::ImmersiveClimbing) &&
              before->Get(FitKey::OwnRenderScale) == 85 && core::Fit::FromJson(before->Json()) == before, "also where it is not the standard");
    const auto smooth = core::Fit::FromJson(R"({"smooth_turn_dps": 90})");
    Check(smooth && smooth->Json().find("\"smooth_turn_dps\": 90") != std::string::npos &&
              smooth->Get(FitKey::TurnDegrees) == 45, "the smooth rate persists apart from the default snap angle");
    for (const char* text : {"", "not json", "[]", "7", "null", "\"text\"", "{\"turn_degrees\": 90", "{\"turn_degrees\": 90} x", "{\"turn_degrees\": 1e999}"})
        Check(!core::Fit::FromJson(text).has_value(), text);
    // An object with nothing that fits in it is a fit that has never been changed.
    for (const char* text : {"{}", "{\"extra\": 1}", "{\"turn_degrees\": \"90\"}", "{\"turn_degrees\": null}", "{\"turn_degrees\": [90]}", "{\"turn_degrees\": {}}"}) {
        const auto fit = core::Fit::FromJson(text);
        Check(fit.has_value() && *fit == standard, text);
    }

    auto fit = core::Fit::FromJson(R"({"version": 9, "turn_degrees": 90, "vibration_percent": 9999, "camera_height_cm": -50, "extra": 1})");
    Check(fit && fit->Get(FitKey::TurnDegrees) == 90 && fit->Get(FitKey::Vibration) == 150 && fit->Get(FitKey::CameraHeight) == -20, "a value out of range is clamped");
    Check(fit->Get(FitKey::SubtitleBelow) == 15 && fit->Get(FitKey::SubtitleDistance) == 1.75f, "one that is missing is standard");
    // The sharpness and the size of the world left the menus on 25 December 2026. His file of that day has the first of them.
    auto old = core::Fit::FromJson(R"({"version": 4, "camera_height_cm": 20, "sharpness_percent": 15, "world_scale_percent": 112})");
    Check(old && old->Get(FitKey::Sharpness) == 0, "a sharpness that was saved has no effect");
    old->Set(FitKey::CameraHeight, 10);
    old->Set(FitKey::Sharpness, 65);  // a trial of the lab
    Check(old->Get(FitKey::Sharpness) == 65 && old->Json().find("\"sharpness_percent\": 15,") != std::string::npos, "and stays in the file as it was, whatever else is saved");
    Check(old->Json().find("world") == std::string::npos, "the size of the world is a key that is gone");
    fit = core::Fit::FromJson(R"({"turn_degrees": 50, "subtitle_distance_m": 2.1, "vibration_percent": 1e300, "camera_height_cm": -1e300})");
    Check(fit && fit->Get(FitKey::TurnDegrees) == 45 && fit->Get(FitKey::SubtitleDistance) == 2 && fit->Get(FitKey::Vibration) == 150 &&
              fit->Get(FitKey::CameraHeight) == -20,
          "one between steps is snapped, and a huge one is the most");
    fit = core::Fit::FromJson(R"({"turn_degrees": "far", "camera_height_cm": 5})");
    Check(fit && fit->Get(FitKey::TurnDegrees) == 45 && fit->Get(FitKey::CameraHeight) == 5, "a bad key does not spoil the others");
    // A file from before the camera could not move back has a key that nothing reads now.
    fit = core::Fit::FromJson(R"({"camera_back_cm": 7, "turn_degrees": 60})");
    Check(fit && fit->Get(FitKey::TurnDegrees) == 60 && fit->Get(FitKey::CameraHeight) == 0 && fit->Get(FitKey::CrouchDepth) == 25, "a key that is gone is let be");
    // While version 3 was written the view stood 12 cm lower.
    const char* his = R"({"version": 3, "camera_height_cm": 20, "smooth_turn_dps": 60, "truck_seat_cm": 2, "board_height_cm": 2, "motorcycle_seat_cm": 2, "gloves_only": 1})";
    fit = core::Fit::FromJson(his);
    Check(fit && fit->Get(FitKey::CameraHeight) == 8 && fit->Get(FitKey::TruckSeat) == 2 && fit->Get(FitKey::BoardHeight) == 2 &&
              fit->Get(FitKey::MotorcycleSeat) == 2 && fit->Get(FitKey::SmoothTurn) == 60 && fit->On(FitKey::GlovesOnly),
          "the height he chose stands where it stood, and nothing else changes");
    Check(core::Fit::FromJson(his) == fit, "a file that nobody has saved since gives the same at every start");
    auto again = fit;
    for (int start = 0; start < 3; ++start) again = core::Fit::FromJson(again->Json());
    Check(again == fit && again->Json().find("\"version\": 4") != std::string::npos, "and once it is saved it is never converted again");
    Check(core::Fit::FromJson(R"({"version": 3, "camera_height_cm": 0})")->Get(FitKey::CameraHeight) == 0, "a height never touched stays untouched");
    Check(core::Fit::FromJson(R"({"version": 3, "camera_height_cm": -15})")->Get(FitKey::CameraHeight) == -20, "and one out of reach is the least");
    for (const char* older : {R"({"camera_height_cm": 5})", R"({"version": 1, "camera_height_cm": 5})", R"({"version": 2, "camera_height_cm": 5})", R"({"version": 4, "camera_height_cm": 5})"})
        Check(core::Fit::FromJson(older)->Get(FitKey::CameraHeight) == 5, "a file from before the lower view, and one from after it, says what it means");
    fit = core::Fit::FromJson("\xEF\xBB\xBF{\"turn_degrees\": 75}");
    Check(fit && fit->Get(FitKey::TurnDegrees) == 75, "a file with a byte order mark");
}

void MenuButtonProfile() {
    Check(core::Fit{}.MenuBinding() == core::MenuButton::LeftMenu &&
              core::Fit::FromJson(R"({"player_frames":1})")->MenuBinding() == core::MenuButton::LeftMenu,
          "new and existing profiles keep the original Menu button");
    for (const auto value : {"0", "1", "2"}) {
        const auto saved = std::string(R"("menu_button": )") + value;
        const auto fit = core::Fit::FromJson("{" + saved + "}");
        Check(fit && fit->Json().find(saved) != std::string::npos && core::Fit::FromJson(fit->Json()) == fit,
              "the Menu button choice survives a restart even as the only Player preference");
    }
    for (const auto value : {"-1", "3", "1.5", "true", "\"2\"", "null"}) {
        const auto fit = core::Fit::FromJson(std::string(R"({"player_frames":1,"menu_button":)") + value + "}");
        Check(fit && fit->MenuBinding() == core::MenuButton::LeftMenu && fit->Json().find("\"player_frames\": 1") != std::string::npos,
              "invalid Menu settings keep the default without changing other options");
    }
}

void KeepControllerLayouts() {
    const std::string touch = "[0,1,2,4,3,5,6,7,8,9,10,12,11]", index = "[13,1,2,5,4,3,6,8,7,10,9,11,12]";
    for (int profile : {0, 1}) {
        const auto controls = "\"control_profile\": " + std::to_string(profile) + ",\n  \"control_map\": " +
                              (profile ? index : touch) + ",\n  \"control_other\": " + (profile ? touch : index);
        auto fit = core::Fit::FromJson("{\"version\":4,\"menu_button\":0,\"arm_reach_cm\":[62,78]," + controls + "}");
        Check(fit && fit->Controls().profile == profile && fit->Controls().sources[0] == (profile ? 13 : 0) &&
              fit->arm_reach().measured() && fit->Player().vr_controller_compatibility, "both layouts work with calibrated arms");
        fit->Set(FitKey::BoardLean, 1);
        fit->Set(FitKey::AimWeight, 1);
        fit->Set(FitKey::VehicleVisor, 0);
        fit->Player().vr_controller_compatibility = false;
        const auto json = fit->Json();
        Check(json.find(controls) != std::string::npos && core::Fit::FromJson(json) == fit,
              "both layouts survive changes to comfort, aiming and controller compatibility");
    }
    const std::string layout = R"("control_profile":0,"control_map":[1,0,2,4,3,5,6,7,8,9,10,11,12])";
    const auto imported = core::Fit::FromJson("{" + layout + "}");
    const auto edited = core::Fit::FromJson("{\"menu_button\":2," + layout + "}");
    Check(imported && imported->MenuBinding() == core::MenuButton::LeftStick &&
          edited == imported, "a complete layout takes precedence over a legacy shortcut");
    for (const auto& bad : {index, std::string("[0,1,2,3,4,5,6,7,8,9,10,11,11]"),
                             std::string("[0,1,2,3,4,5,6,11,8,9,10,7,12]")}) {
        auto fit = core::Fit::FromJson("{\"menu_button\":2,\"control_profile\":0,\"control_map\":" + bad + "}");
        Check(fit && fit->MenuBinding() == core::MenuButton::RightStick && fit->Json().find("control_") == std::string::npos,
              "reject a malformed layout without changing the supported shortcut");
    }
}

void ControllerProfiles() {
    const auto quest = core::Fit::FromJson(R"({"menu_button":2})");
    Check(quest && quest->Controls().Simple() && quest->Controls().sources[0] == 2 && quest->Controls().sources[2] == 0,
          "the previous right stick shortcut moves jump exactly once");
    for (const int profile : {0, 1}) {
        core::ControlMap map{profile};
        for (int slot = 0; slot < 13; ++slot) {
            for (int source = -1; source <= 14; ++source) {
                auto candidate = map;
                candidate.sources[slot] = source;
                Check(candidate.Valid() == (source == slot || (profile == 1 && source == 13 && slot < 7)),
                      "only the spare Index pad may replace a button without freeing an input");
            }
            for (int second = 0; second < 13; ++second) {
                auto candidate = map;
                std::swap(candidate.sources[slot], candidate.sources[second]);
                const auto group = [](int i) { return i < 7 ? 0 : i < 11 ? 1 : 2; };
                Check(candidate.Valid() == (group(slot) == group(second)), "buttons, pressures and sticks keep their types");
                Check(core::ControlMap::Unpack(candidate.Packed()) == candidate, "all controls travel together");
            }
        }
    }
    const auto custom = core::Fit::FromJson(R"({"control_profile":1,"control_map":[13,1,2,4,3,5,6,10,7,9,8,12,11],)"
                                            R"("control_other":[1,0,2,3,4,5,6,7,8,9,10,11,12],"vr_controller_compatibility":1})");
    Check(custom && !custom->Controls().Simple() && custom->Controls().profile == 1 && custom->Controls().sources[0] == 13 &&
              core::Fit::FromJson(custom->Json()) == custom && custom->Json().find("control_other") != std::string::npos,
          "each controller keeps its own custom layout across a restart");
    for (const auto bad : {R"({"control_profile":1})", R"({"control_profile":false,"control_map":[]})",
                           R"({"control_profile":0,"control_map":[13,1,2,3,4,5,6,7,8,9,10,11,12]})",
                           R"({"control_profile":1,"control_map":[0,1,2,4,4,5,6,7,8,9,10,11,12]})",
                           R"({"control_profile":0,"control_map":[1,0,2,3,4,5,6,7,8,9,10,11,12],"control_other":[]})"}) {
        const auto recovered = core::Fit::FromJson(bad);
        Check(recovered && recovered->Controls() == core::ControlMap{}, "a broken map never leaves an action inaccessible");
    }
}

void PlayerProfile() {
    Check(core::Fit{}.Player().vr_controller_compatibility, "new players start with controller compatibility");
    auto compatible = core::Fit::FromJson(R"({"vr_controller_compatibility":1})");
    Check(compatible && compatible->Player().vr_controller_compatibility &&
              compatible->Json().find("\"vr_controller_compatibility\": 1") != std::string::npos &&
              core::Fit::FromJson(compatible->Json()) == compatible,
          "controller compatibility survives a save without any other Player settings");
    compatible->Player().vr_controller_compatibility = false;
    Check(compatible->Json().find("\"vr_controller_compatibility\": 0") != std::string::npos &&
              core::Fit::FromJson(compatible->Json()) == compatible,
          "turning compatibility off survives a restart");
    for (const auto value : {"2", "0.5", "false", "\"0\"", "null"}) {
        auto invalid = core::Fit::FromJson(std::string(R"({"player_frames":1,"vr_controller_compatibility":)") + value + "}");
        Check(invalid && invalid->Player().vr_controller_compatibility && invalid->Player().frames == 1,
              "invalid controller settings keep the default and preserve other settings");
    }
    auto partial = core::Fit::FromJson(R"({"player_picture":2,"own_render_scale_percent":55})");
    Check(partial && partial->Player().vr_controller_compatibility &&
              partial->Player().picture == 2 && partial->Get(FitKey::OwnRenderScale) == 80,
          "older profiles gain controller compatibility and keep One eye at a minimum scale of 80 percent");
    auto frames = core::Fit::FromJson(R"({"player_frames":1})");
    Check(frames && frames->Player().frames == 1 && frames->Get(FitKey::RenderScale) >= 80,
          "even a profile with just the frame choice keeps it");
    for (int route : {2, 3}) {
        auto legacy = core::Fit::FromJson(R"({"player_picture":2,"own_render_scale_percent":90,"render_scale_percent":95,"player_frames":)"
                                          + std::to_string(route) + "}");
        Check(legacy && legacy->Player().frames == 1 && legacy->Player().picture == 2 &&
              legacy->Get(FitKey::RenderScale) == 95 && legacy->Get(FitKey::OwnRenderScale) == 90 &&
              core::Fit::FromJson(legacy->Json()) == legacy, "a legacy bridge choice opens without native generation, preserving both scales");
    }
    auto hz = core::Fit::FromJson(R"({"triple_72":1})");
    Check(hz && hz->Player().triple72, "72 Hz option without other preferences");
    auto ultra = core::Fit::FromJson(R"({"quad_80":1,"ultra":1,"graphics":[2,1,0,2,1,0,2,1]})");
    Check(ultra && ultra->Player().ultra && ultra->Player().quad80 && !ultra->Player().triple72 &&
          ultra->Player().graphics == std::array<int, 8>{2,1,0,2,1,0,2,1} &&
          core::Fit::FromJson(ultra->Json()) == ultra, "custom Ultra graphics and 80 Hz economy round trip");
    if (ultra) {
        ultra->Player().ultra = false;
        Check(core::Fit::FromJson(ultra->Json()) == ultra, "switching Ultra off keeps custom graphics");
    }
    auto invalid_graphics = core::Fit::FromJson(R"({"quad_80":2,"ultra":1,"graphics":[2,1,3.5,2,1,3,2,1]})");
    Check(invalid_graphics && !invalid_graphics->Player().ultra && !invalid_graphics->Player().quad80 &&
          invalid_graphics->Player().graphics == std::array<int, 8>{}, "a malformed preset cannot enable graphics overrides");
    auto defaults = core::Fit::FromJson(R"({"ultra":1})");
    Check(defaults && defaults->Player().ultra && defaults->Player().graphics == std::array<int, 8>{},
          "Ultra without explicit levels defaults to Low");
    for (const int requested : {0, 72, 80, 90, 120}) {
        auto manual = core::Fit{};
        manual.Player().preferred_hz = requested;
        manual.Set(FitKey::OwnRenderScale, 50);
        manual.Set(FitKey::RenderScale, 75);
        auto opened = core::Fit::FromJson(manual.Json());
        Check(opened && opened->Player().preferred_hz == requested && opened->Get(FitKey::OwnRenderScale) == 50 &&
                  opened->Get(FitKey::RenderScale) == 75 && *opened == manual,
              "manual scales survive reading the Player options and reloading the profile");
    }
    auto unknown = core::Fit::FromJson(R"({"preferred_hz":95,"triple_72":1})");
    Check(unknown && !unknown->Player().preferred_hz && unknown->Player().triple72,
          "an unsupported refresh hint falls back to automatic without changing the 72 Hz choice");
    auto old = core::Fit::FromJson(R"({"own_frames":0,"first_steps":1})");
    Check(old && old->Player().frames == 1 && old->Player().guided, "older standalone players retain their first steps and frames");
    old->Player().quality = 3;
    old->Player().triple72 = true;
    old->Player().picture = 1;
    Check(core::Fit::FromJson(old->Json()) == old, "player-only preferences survive a full round trip");
    Check(core::Fit{}.WheelTutorial() == 3 && old->WheelTutorial() == 0, "old players can learn the wheel even after dismissing the first guide");
    for (const auto bad_stage : {"-1", "1.5", "4", "true", "\"2\""}) {
        const auto parsed = core::Fit::FromJson(std::string(R"({"first_steps":1,"wheel_tutorial":)") + bad_stage + "}");
        Check(parsed && parsed->WheelTutorial() == 0, "invalid wheel progress starts the lesson from the beginning");
    }
    for (const int stage : {1, 2, 3}) {
        const auto saved = R"({"version":4,"first_steps":1,"wheel_tutorial":)" + std::to_string(stage) + "}";
        auto fit = core::Fit::FromJson(saved);
        Check(fit && fit->Player().guided && fit->WheelTutorial() == stage, "the wheel is tracked separately from first steps");
        fit->Player().quality = 3;
        fit->Player().vr_controller_compatibility = false;
        const auto key = "\"wheel_tutorial\": " + std::to_string(stage);
        Check(fit->Json().find(key) != std::string::npos && core::Fit::FromJson(fit->Json()) == fit,
              "disabling controller compatibility preserves the wheel lesson");
        Check(fit->Set(FitKey::TipsSeen, 0) && fit->Json().find("wheel_tutorial") == std::string::npos &&
                  fit->Player().guided && fit->Player().quality == 3 && !fit->Player().vr_controller_compatibility,
              "resetting tutorials also replays the wheel but keeps other choices");
    }
    auto bad = core::Fit::FromJson(R"({"player_quality":99,"player_picture":-1,"player_frames":1.5,"triple_72":2})");
    Check(bad && bad->Player().quality == 2 && bad->Player().picture == 0 && bad->Player().frames == 0 && !bad->Player().triple72,
          "invalid options never reach an array index");
}

}  // namespace

int main() {
    Ranges();
    Showing();
    Setting();
    Stepping();
    Writing();
    Learning();
    Reading();
    MenuButtonProfile();
    KeepControllerLayouts();
    ControllerProfiles();
    PlayerProfile();
}
