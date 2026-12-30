// The player's own fit of the mod: what suits one body and one taste, such as how high the eyes sit or how hard the
// controllers shake. Never a switch for a feature. The maintainer asked for three choices on 21 December 2026, and
// for the player's room and the ways to see a scene on 25 December.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "core/arm_reach.h"
#include "core/control_map.h"
#include "core/tip_memory.h"
#include "core/ui_language.h"
#include "core/wheel_tutorial.h"

namespace core {

struct JsonValue;

enum class FitKey : std::size_t {
    CameraHeight, TurnDegrees, CrouchDepth, Vibration, SubtitleDistance, SubtitleBelow, Sharpness, RenderScale, SmoothTurn, TruckSeat,
    BoardHeight, AutoReload, ImmersiveGrenades, WristAlways, MotorcycleSeat, GlovesOnly, MagazineOnB, ClimbWithBoth, ThrowStrength,
    ImmersiveClimbing, OwnRenderScale, LeanLight, SoonerHands, WatchBuzz, RoomEyes, GameNotices, SceneWay, TipsWhen, Tips,
    TipsSeen, PunchOnB, ShouldersLower, BreathPace, RunPace, FpsOverlay, LadderPlacement, AimWeight, BoardLean, VehicleVisor,
    PhysicalReload, Count
};

struct FitRange {
    std::string_view key, label, unit, hint;  // `key` is the name in the file
    float least, most, step, standard;
    int decimals;
};

// Off, every scene of the game is flat whatever his file holds, and the choice has no row in the VR menu. The launcher has the same word,
// SCENES_IN_DEPTH in tools/launcher/fit.py, and its test holds the two together. It goes once his headset has judged the scenes.
inline constexpr bool kScenesInDepth = true;

const FitRange& RangeOf(FitKey key);
bool IsChoice(FitKey key);  // on or off, with no number to show

// Persisted in fit.json. A stick choice exchanges that click with the left controller's Menu button.
enum class MenuButton { LeftMenu = 0, LeftStick = 1, RightStick = 2 };

// Only a player profile carries these choices. Indices follow the menu, independently of the developer commands.
struct PlayerOptions {
    int quality = 2;    // Light, Medium, Detail, Maximum
    int picture = 0;    // Balanced, Quality, Performance (one eye)
    int frames = 0;     // Native Framegen, Native without Framegen
    bool triple72 = false;
    bool guided = false;
    int wheel_tutorial = WheelTutorial::kStart;
    int preferred_hz = 0;  // Launcher guidance only. OpenXR supplies the actual refresh period.
    bool quad80 = false;
    bool ultra = false;
    bool vr_controller_compatibility = true;
    ControlMap controls, other_controls{1};
    bool ReadControls(const JsonValue& root);
    // Texture, clouds, terrain, shadows, objects, reflections, occlusion, translucency.
    std::array<int, 8> graphics{};  // 0 low, 1 medium, 2 high. Kept when Ultra is off.
    std::string GraphicsJson() const;
    bool ReadGraphics(const JsonValue& value);
    static constexpr bool SupportsRateHint(int hz) {
        return hz == 0 || hz == 72 || hz == 80 || hz == 90 || hz == 120;
    }
    bool operator==(const PlayerOptions&) const = default;
};

class Fit {
public:
    Fit();  // every value at its standard

    float Get(FitKey key) const;
    bool On(FitKey key) const { return Get(key) > 0; }
    // Clamped to the range, and to a whole number of steps from its least. True if the value changed.
    bool Set(FitKey key, float value);
    bool Step(FitKey key, int steps);  // Set(Get + steps * step)
    // What he has learned of the tutorial. TipsSeen counts it: setting that to 0 forgets it all, and to the most, which only a trial does,
    // knows it all for good.
    const TipMemory& tips() const { return tips_; }
    bool SetTips(const TipMemory& tips);
    ArmReach arm_reach() const { return arm_reach_; }
    void SetArmReach(ArmReach reach) { arm_reach_ = reach.measured() ? reach : ArmReach{}; }
    UiLanguage language() const { return language_; }
    void SetLanguage(UiLanguage language) { language_ = language; }
    PlayerOptions& Player();
    ControlMap Controls() const { return player_ ? player_->controls : ControlMap{}; }
    MenuButton MenuBinding() const {
        const int menu = Controls().sources[0];
        return menu >= 0 && menu <= 2 ? static_cast<MenuButton>(menu) : MenuButton::LeftMenu;
    }
    int WheelTutorial() const { return player_ ? player_->wheel_tutorial : core::WheelTutorial::kDone; }
    bool GuideClosed() const { return player_ && player_->guided; }
    // As the panel shows it: the number with its decimals, then the unit, such as "45°", "1.75 m" and "100 %", or a word.
    std::string Value(FitKey key) const;

    // Persist independent height adjustments. Version 1 stored the truck seat relative to walking height.
    std::string Json() const;
    // Invalid keys keep their standard and out-of-range values are clamped. Older profiles carry forward the walking
    // offset previously used on each ride, and version 3 the height over the ground that its walking offset stood for.
    // Text that is not a JSON object gives nothing. The sharpness left the menus on 25 December 2026 and starts at 0 whatever
    // the file says: only `panel set` of the lab changes it, for as long as the mod runs, and the file keeps the value it had.
    static std::optional<Fit> FromJson(std::string_view json);

    bool operator==(const Fit&) const = default;

private:
    std::array<float, static_cast<std::size_t>(FitKey::Count)> values_;
    std::optional<float> old_sharpness_;  // of the file, which nothing uses
    TipMemory tips_;
    ArmReach arm_reach_;
    std::optional<PlayerOptions> player_;
    UiLanguage language_ = UiLanguage::English;
};

}  // namespace core
