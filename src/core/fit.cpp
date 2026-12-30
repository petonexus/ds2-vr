#include "core/fit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/json.h"
#include "core/json_read.h"

namespace core {
namespace {

constexpr std::array<FitRange, static_cast<std::size_t>(FitKey::Count)> kRanges{{
    {"camera_height_cm", "Camera height", "cm", "Adjust your eye height on foot", -20, 20, 1, 0, 0},
    {"turn_degrees", "Snap angle", "°", "Degrees per step when Smooth turn is off", 15, 90, 15, 45, 0},
    {"crouch_depth_cm", "Crouch depth", "cm", "How far to lower your head to crouch", 15, 40, 5, 25, 0},
    {"vibration_percent", "Vibration", "%", "Controller vibration strength", 10, 150, 10, 100, 0},
    {"subtitle_distance_m", "Subtitle distance", "m", "", 1, 3, 0.25f, 1.75f, 2},
    {"subtitle_below_degrees", "Subtitle angle below eye level", "°", "", 0, 35, 5, 15, 0},
    {"sharpness_percent", "Sharpness", "%", "Fine detail in the headset", 0, 100, 5, 0, 0},
    {"render_scale_percent", "Render scale", "%", "Render resolution per eye before upscaling.", 50, 100, 5, 60, 0},
    {"smooth_turn_dps", "Smooth turn", "°/s", "Speed at full tilt. Set to zero for snap turns.", 0, 180, 15, 0, 0},
    {"truck_seat_cm", "Truck seat", "cm", "Adjust your eye height in the truck", -30, 30, 1, -11, 0},
    {"board_height_cm", "Board height", "cm", "Adjust your eye height on the board", -20, 20, 1, 0, 0},
    {"auto_reload", "Automatic reload", "", "When off, take a magazine from your hip and insert it. Pull the bolt on the rifle.", 0, 1, 1, 0, 0},
    {"immersive_grenades", "Immersive grenades", "", "Grip to aim, trigger to throw. When on, swing and release Grip.", 0, 1, 1, 0, 0},
    {"wrist_always", "Wrist always shown", "", "When off, look at your wrist to see the display.", 0, 1, 1, 1, 0},
    {"motorcycle_seat_cm", "Motorcycle seat", "cm", "Adjust your eye height on the motorcycle", -20, 20, 1, -9, 0},
    {"gloves_only", "Gloves only", "", "Hide your body on foot and on the board. Your hands stay visible.", 0, 1, 1, 0, 0},
    {"magazine_on_b", "Eject only with B", "", "When off, an empty magazine drops automatically.", 0, 1, 1, 0, 0},
    {"climb_with_both", "Two hands on ledges", "", "Grip a ledge with both hands and pull down. Turn off to use one hand.", 0, 1, 1, 0, 0},
    {"throw_strength_percent", "Throw strength", "%", "At 100%, an immersive throw matches your hand speed.", 100, 300, 10, 210, 0},
    {"immersive_climbing", "Ropes and ladders by hand", "", "Turn off to climb with the stick. When on, the stick still lets you descend ropes and exit at the top of a ladder.", 0, 1, 1, 1, 0},
    {"own_render_scale_percent", "Render scale", "%", "Render resolution per eye before upscaling.", 50, 100, 5, 80, 0},
    {"lean_light", "Show the side that pulls", "", "A light shows which way the load pulls when you lose balance.", 0, 1, 1, 0, 0},
    {"sooner_hands", "Sooner hands", "", "Experimental. Reduces free-hand lag but may make movement less smooth.", 0, 1, 1, 0, 0},
    {"watch_buzz", "Watch buzzes", "", "Left controller alerts for messages, calls and danger", 0, 1, 1, 1, 0},
    {"room_first_person", "First person in the room", "", "When off, the private room appears on a flat screen.", 0, 1, 1, 1, 0},
    {"game_notices", "Notices in the corner", "kind", "Choose which game messages appear at the top left.", 0, 2, 1, 2, 0},
    {"scene_way", "Scenes", "way", "Watch scenes in a 3D window or all around you.", 1, 2, 1, 1, 0},
    {"tips_when", "Tutorial", "when", "Until learned hides a tip after 3 successful gestures. It returns after 14 days without that gesture.", 0, 2, 1, 1, 0},
    {"tips", "Tip size", "size", "Tips appear at the bottom left.", 1, 2, 1, 1, 0},
    {"tips_seen", "Reset tutorials", "seen", "Show all tips again until you learn each gesture.", 0, 32, 1, 0, 0},  // TipMemory::kRoom
    {"punch_on_b", "Punch on B too", "", "When off, use your hands to punch. B will not throw a punch.", 0, 1, 1, 0, 0},
    {"shoulders_lower_cm", "Lower shoulders", "cm", "Lower the shoulders relative to your head.", 0, 8, 1, 0, 0},
    {"breath_pace_percent", "Crouch speed while holding breath", "%", "Extra crouch speed while holding your breath", 0, 60, 10, 30, 0},
    {"run_pace_percent", "Run with your arms", "%", "Extra running speed while swinging your arms", 0, 60, 10, 20, 0},
    {"fps_overlay", "Show FPS in VR", "", "Peak is the longest gap between new pairs. Submitted includes generated frames and repeats. Press F6 for OFXR.", 0, 1, 1, 0, 0},
    {"ladder_placement", "Ladder placement", "mode", "Aim with your hands, a level right controller or the center of your view.", 0, 2, 1, 0, 0},
    {"aim_weight", "Light aim damping", "", "Smooth small movements while aiming long guns. Large turns stay direct.", 0, 1, 1, 0, 0},
    {"board_lean", "Lean to steer the board", "", "Lean your head and torso together to turn. The left stick takes priority.", 0, 1, 1, 0, 0},
    {"vehicle_visor", "Full vehicle visor", "", "Hold left Grip by your left ear for the compass and distances. Turn off for a compact view.", 0, 1, 1, 1, 0},
    {"physical_reload", "Physical magazine insertion", "", "For manual reloads, push the magazine straight up until it clicks, then release. Turn off for assisted insertion.", 0, 1, 1, 0, 0},
}};

std::size_t Index(FitKey key) { return static_cast<std::size_t>(key); }

// The whole number of steps from the least that is nearest, inside the range. Worked in double and rounded to the
// decimals the range shows, so nothing drifts when steps are added up.
float Snap(const FitRange& range, double value) {
    const double last = std::floor((range.most - range.least) / range.step + 1e-6);
    const double steps = std::clamp(std::round((value - range.least) / range.step), 0.0, last);
    const double scale = std::pow(10.0, range.decimals);
    return static_cast<float>(std::round((range.least + steps * range.step) * scale) / scale);
}

std::string Number(float value, int decimals) {
    char text[32];
    std::snprintf(text, sizeof text, "%.*f", decimals, static_cast<double>(value));
    return text;
}

}  // namespace

const FitRange& RangeOf(FitKey key) { return kRanges[Index(key)]; }

bool IsChoice(FitKey key) { return RangeOf(key).unit.empty(); }

Fit::Fit() {
    for (std::size_t i = 0; i < values_.size(); ++i) values_[i] = kRanges[i].standard;
}

float Fit::Get(FitKey key) const { return values_[Index(key)]; }

bool Fit::Set(FitKey key, float value) {
    if (std::isnan(value)) return false;
    const float snapped = Snap(RangeOf(key), value);
    if (key == FitKey::TipsSeen) {
        if (snapped > 0 && snapped < RangeOf(key).most) return false;
        TipMemory all;
        if (snapped > 0) all.uses.fill({TipMemory::kLearned, 0xFFFF});
        const bool changed = SetTips(all);
        const int stage = snapped > 0 ? core::WheelTutorial::kDone : core::WheelTutorial::kStart;
        if (!player_ || player_->wheel_tutorial == stage) return changed;
        player_->wheel_tutorial = stage;
        return true;
    }
    const bool changed = snapped != values_[Index(key)];
    values_[Index(key)] = snapped;
    return changed;
}

bool Fit::SetTips(const TipMemory& tips) {
    const bool changed = tips != tips_;
    tips_ = tips;
    values_[Index(FitKey::TipsSeen)] = static_cast<float>(tips.Tried());
    return changed;
}

bool Fit::Step(FitKey key, int steps) { return Set(key, Get(key) + static_cast<float>(steps) * RangeOf(key).step); }

std::string Fit::Value(FitKey key) const {
    if (IsChoice(key)) return On(key) ? "On" : "Off";
    if (key == FitKey::SmoothTurn && Get(key) == 0) return "Off";
    if (key == FitKey::GameNotices) return std::array{"Off", "Important", "All"}.at(static_cast<std::size_t>(Get(key)));
    if (key == FitKey::LadderPlacement) return std::array{"Immersive", "Stabilized", "Head aiming"}.at(static_cast<std::size_t>(Get(key)));
    if (key == FitKey::SceneWay) return std::array{"Window", "Around you"}.at(static_cast<std::size_t>(Get(key) - RangeOf(key).least));
    if (key == FitKey::TipsWhen) return std::array{"Never", "Until learned", "Always"}.at(static_cast<std::size_t>(Get(key)));
    if (key == FitKey::Tips) return std::array{"Small", "Large"}.at(static_cast<std::size_t>(Get(key) - RangeOf(key).least));
    const auto& range = RangeOf(key);
    // The degree sign touches its number; the other units stand apart from it.
    return Number(Get(key), range.decimals) + (range.unit.starts_with("°") ? "" : " ") + std::string(range.unit);
}

PlayerOptions& Fit::Player() {
    // Import old and developer profiles at the previous Player minimum. Merely
    // reading the options later must not raise a scale the player lowered.
    if (!player_) {
        player_.emplace();
        for (auto key : {FitKey::RenderScale, FitKey::OwnRenderScale}) Set(key, std::max(80.0f, Get(key)));
    }
    return *player_;
}

std::string ControlMap::Json() const {
    std::string out = "[";
    for (const int source : sources) {
        if (out.size() > 1) out += ',';
        out += std::to_string(source);
    }
    return out + ']';
}

bool ControlMap::Read(const JsonValue& values) {
    if (!values.IsArray() || values.items.size() != sources.size()) return false;
    auto next = *this;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        const auto& v = values.items[i];
        if (!v.IsNumber() || v.number < 0 || v.number > 13 || std::trunc(v.number) != v.number) return false;
        next.sources[i] = static_cast<int>(v.number);
    }
    if (!next.Valid()) return false;
    *this = next;
    return true;
}

bool PlayerOptions::ReadControls(const JsonValue& root) {
    const auto* profile = root.Find("control_profile");
    const auto* map = root.Find("control_map");
    const auto* other = root.Find("control_other");
    const auto* menu = root.Find("menu_button");
    if (menu && (!menu->IsNumber() || menu->number < 0 || menu->number > 2 || std::trunc(menu->number) != menu->number))
        return false;
    if (!profile && !map && !other) {
        // Older clients send only the shortcut, or omit the entire section.
        if (!menu) return true;
        const int choice = static_cast<int>(menu->number);
        auto& sources = controls.sources;
        if (auto it = std::ranges::find(sources, choice); it != sources.end()) std::swap(*it, sources[0]);
        else sources[0] = choice;  // Index has one spare button.
        return true;
    }
    if (!profile || !profile->IsNumber() || (profile->number != 0 && profile->number != 1) || !map) return false;
    ControlMap active{static_cast<int>(profile->number)};
    auto inactive = controls.profile == active.profile ? other_controls : controls;
    if (!active.Read(*map) || (other && !inactive.Read(*other))) return false;
    controls = active;
    other_controls = inactive;
    return true;
}

std::string PlayerOptions::GraphicsJson() const {
    std::string out = "[";
    for (const int level : graphics) {
        if (out.size() > 1) out += ',';
        out += std::to_string(level);
    }
    return out + ']';
}

bool PlayerOptions::ReadGraphics(const JsonValue& value) {
    if (!value.IsArray() || value.items.size() != graphics.size()) return false;
    auto next = graphics;
    for (std::size_t i = 0; i < next.size(); ++i) {
        const auto& v = value.items[i];
        if (!v.IsNumber() || v.number < 0 || v.number > 2 || std::trunc(v.number) != v.number) return false;
        next[i] = static_cast<int>(v.number);
    }
    graphics = next;
    return true;
}

std::string Fit::Json() const {
    std::string out = "{\n  \"version\": 4";
    for (std::size_t i = 0; i < values_.size(); ++i) {
        if (i == Index(FitKey::TipsSeen)) continue;  // a count of what stands below by name
        const bool old = i == Index(FitKey::Sharpness);
        if (old ? !old_sharpness_ : i >= Index(FitKey::TruckSeat) && values_[i] == kRanges[i].standard) continue;  // later additions, only once changed
        out += ",\n  " + JsonText(kRanges[i].key) + ": " + Number(old ? *old_sharpness_ : values_[i], kRanges[i].decimals);
    }
    if (player_) {
        out += ",\n  \"player_quality\": " + std::to_string(player_->quality);
        out += ",\n  \"player_picture\": " + std::to_string(player_->picture);
        out += ",\n  \"player_frames\": " + std::to_string(player_->frames);
        if (player_->guided) out += ",\n  \"first_steps\": 1";
        if (player_->wheel_tutorial) out += ",\n  \"wheel_tutorial\": " + std::to_string(player_->wheel_tutorial);
        if (player_->triple72) out += ",\n  \"triple_72\": 1";
        if (player_->quad80) out += ",\n  \"quad_80\": 1";
        if (player_->ultra) out += ",\n  \"ultra\": 1";
        out += ",\n  \"vr_controller_compatibility\": " + std::to_string(player_->vr_controller_compatibility);
        out += ",\n  \"menu_button\": " + std::to_string(static_cast<int>(MenuBinding()));
        if (!player_->controls.Simple() || player_->other_controls != ControlMap{1}) {
            out += ",\n  \"control_profile\": " + std::to_string(player_->controls.profile);
            out += ",\n  \"control_map\": " + player_->controls.Json();
            out += ",\n  \"control_other\": " + player_->other_controls.Json();
        }
        if (player_->ultra || std::ranges::any_of(player_->graphics, [](int value) { return value != 0; }))
            out += ",\n  \"graphics\": " + player_->GraphicsJson();
        if (player_->preferred_hz) out += ",\n  \"preferred_hz\": " + std::to_string(player_->preferred_hz);
        if (Get(FitKey::RenderScale) < 80 || Get(FitKey::OwnRenderScale) < 80)
            out += ",\n  \"player_scale_min\": 50";
    }
    if (arm_reach_.measured())
        out += ",\n  \"arm_reach_cm\": [" + std::to_string(arm_reach_.cm[0]) + ", " + std::to_string(arm_reach_.cm[1]) + "]";
    if (tips_.Tried()) out += ",\n  \"tips_learned\": " + tips_.Json();
    if (language_ == UiLanguage::Portuguese) out += ",\n  \"ui_language\": 1";
    return out + "\n}\n";
}

std::optional<Fit> Fit::FromJson(std::string_view json) {
    std::string error;
    const auto root = ReadJson(json, error);
    if (!root || !root->IsObject()) return std::nullopt;
    Fit fit;
    if (const auto* reach = root->Find("arm_reach_cm"); reach && reach->IsArray() && reach->items.size() == 2 &&
        std::ranges::all_of(reach->items, [](const JsonValue& v) {
            return v.IsNumber() && v.number >= ArmReach::kMin && v.number <= ArmReach::kMax && std::trunc(v.number) == v.number;
        })) {
        fit.SetArmReach({{static_cast<int>(reach->items[0].number), static_cast<int>(reach->items[1].number)}});
    }
    // Only new profiles with an explicit low scale opt into the wider range.
    // Initialise Player defaults before reading their separate manual scales.
    if (const auto* minimum = root->Find("player_scale_min"); minimum && minimum->IsNumber() &&
        minimum->number == 50 && root->Find("player_frames")) fit.Player();
    if (const auto* language = root->Find("ui_language"); language && language->IsNumber() && language->number == 1)
        fit.SetLanguage(UiLanguage::Portuguese);
    for (std::size_t i = 0; i < kRanges.size(); ++i) {
        const auto* found = root->Find(kRanges[i].key);
        if (!found || !found->IsNumber() || i == Index(FitKey::TipsSeen)) continue;  // up to R41 that was how often he had seen them
        if (i == Index(FitKey::LadderPlacement) && (found->number > kRanges[i].most || std::trunc(found->number) != found->number)) continue;
        if (i == Index(FitKey::BoardLean) && found->number != 1) continue;  // never round an invalid profile into steering
        if (i == Index(FitKey::SceneWay) && found->number > kRanges[i].most) continue;  // 3 was a way tried in R41: back to the standard one
        const float value = Snap(kRanges[i], found->number);  // as a double: a float cannot hold them all
        if (i == Index(FitKey::Sharpness)) fit.old_sharpness_ = value;
        else fit.values_[i] = value;
    }
    if (root->Find("player_quality") || root->Find("player_picture") || root->Find("player_frames") ||
        root->Find("first_steps") || root->Find("own_frames") || root->Find("triple_72") || root->Find("preferred_hz") ||
        root->Find("quad_80") || root->Find("ultra") || root->Find("graphics") || root->Find("wheel_tutorial") ||
        root->Find("vr_controller_compatibility") || root->Find("menu_button") || root->Find("control_profile") ||
        root->Find("control_map")) {
        const auto index = [&](const char* key, int last, int fallback = 0) {
            const auto* v = root->Find(key);
            if (!v || !v->IsNumber() || v->number < 0 || v->number > last || std::trunc(v->number) != v->number) return fallback;
            return static_cast<int>(v->number);
        };
        auto& options = fit.Player();
        options.quality = index("player_quality", 3, options.quality);
        options.picture = index("player_picture", 2);
        // The former private routes (2 and 3) used the non-native scale. Even a direct
        // Steam start with an old profile must not switch on the mod's generator.
        options.frames = std::min(1, index("player_frames", 3, 1 - index("own_frames", 1, 1)));
        options.guided = index("first_steps", 1) != 0;
        options.wheel_tutorial = index("wheel_tutorial", core::WheelTutorial::kDone);
        options.triple72 = index("triple_72", 1) != 0;
        options.quad80 = index("quad_80", 1) != 0;
        options.ultra = index("ultra", 1) != 0;
        options.vr_controller_compatibility = index("vr_controller_compatibility", 1, options.vr_controller_compatibility) != 0;
        if (!options.ReadControls(*root)) {
            // Discard broken layouts, but keep a valid legacy Menu shortcut when loading a file.
            auto& sources = options.controls.sources;
            std::swap(sources[0], sources[index("menu_button", static_cast<int>(MenuButton::RightStick))]);
        }
        if (const auto* levels = root->Find("graphics"); levels && !options.ReadGraphics(*levels)) options.ultra = false;
        const auto hz = index("preferred_hz", 120);
        if (PlayerOptions::SupportsRateHint(hz)) options.preferred_hz = hz;
    }
    if (const auto* learned = root->Find("tips_learned")) fit.SetTips(TipMemory::FromJson(*learned));
    // Up to R41 their size had Off as well.
    if (const auto* size = root->Find("tips"); size && size->IsNumber() && size->number == 0 && !root->Find("tips_when")) fit.Set(FitKey::TipsWhen, 0);
    const auto* version = root->Find("version");
    if (!version || !version->IsNumber() || version->number < 2) {
        const float walking = fit.Get(FitKey::CameraHeight);
        const auto* seat = root->Find(RangeOf(FitKey::TruckSeat).key);
        const bool chosen = seat && seat->IsNumber();
        fit.Set(FitKey::TruckSeat, walking + (chosen ? std::clamp(fit.Get(FitKey::TruckSeat), -10.f, 10.f) : fit.Get(FitKey::TruckSeat)));
        fit.Set(FitKey::BoardHeight, walking);
    }
    // The motorcycle had no seat of its own then and went by the height on foot. One that was never touched takes the standard seat.
    if ((!version || !version->IsNumber() || version->number < 3) && fit.Get(FitKey::CameraHeight) != 0)
        fit.Set(FitKey::MotorcycleSeat, fit.Get(FitKey::CameraHeight));
    // While version 3 was written the view on foot stood 12 cm lower. A height chosen there stays where it stood, and one that
    // was never touched takes the new view.
    if (version && version->IsNumber() && version->number >= 3 && version->number < 4 && fit.Get(FitKey::CameraHeight) != 0)
        fit.Set(FitKey::CameraHeight, fit.Get(FitKey::CameraHeight) - 12);
    return fit;
}

}  // namespace core
