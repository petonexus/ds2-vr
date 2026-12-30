// The panel of the mod in the headset, laid out and played with Dear ImGui on the CPU. It holds three tabs (the player's
// fit in a few groups, the list for this run, the controls), takes the laser, the trigger, A, B and the stick, and says what the player did.
// Drawing it into a picture is another file's work: this one makes the draw data.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ammo_count.h"
#include "core/art_shapes.h"
#include "core/cargo_facts.h"
#include "core/case_left.h"
#include "core/gear_list.h"
#include "core/goal_arrow.h"
#include "core/scope_view.h"
#include "core/prompt_list.h"
#include "core/ui_language.h"
#include "core/ride_gauge.h"
#include "core/suit_battery.h"
#include "core/vitals.h"
#include "core/wrist_orders.h"
#include "core/wheel_tutorial.h"

namespace core { struct Lesson; struct FpsReading; struct ControlMap; }

struct ImDrawData;
struct ImGuiContext;

namespace render {

inline constexpr std::uint32_t kWheelSize = 720;

// The picture, in pixels. It stands in the room 1.25 by 0.78 m, as far away as it is wide, so the type is large.
inline constexpr std::uint32_t kPanelWidth = 1280, kPanelHeight = 800;

inline constexpr std::uint32_t kGuideWidth = 672, kGuideBar = 84, kGuideHeight = 176;
inline constexpr std::uint32_t kGoalHeight = 342;
inline constexpr std::uint32_t kMonitorWidth = 360, kMonitorHeight = 216, kRideMonitorHeight = 284;
constexpr std::uint32_t MonitorHeight(unsigned batteries) { return kMonitorHeight + batteries * (kRideMonitorHeight - kMonitorHeight); }
inline constexpr std::uint32_t kAmmoWidth = 300, kAmmoHeight = 92;
inline constexpr std::uint32_t kFpsWidth = 504, kFpsHeight = 162;
inline constexpr std::uint32_t kTouchWidth = 300, kTouchHeight = 100;
inline constexpr std::uint32_t kOrdersWidth = 810, kOrdersHeight = 244, kEarOrdersHeight = 192;
inline constexpr std::uint32_t kCompassHeight = 100;
inline constexpr std::uint32_t kRideWidth = 390, kRideHeight = 88;
inline constexpr std::uint32_t kTipWidth = 400, kTipHeight = 112;  // a drawing, what the hands do and what comes of it
inline constexpr float kInteractionWidth = .70f;  // metres at the standard subtitle distance
inline constexpr unsigned kProjectWidth = 360, kProjectHeight = 104;
inline constexpr unsigned kMarkWidth = 256, kMarkHeight = 512;
inline constexpr unsigned kAimDotSize = 64;
inline constexpr unsigned kEdgeWidth = 256, kEdgeHeight = 64;
inline constexpr unsigned kLeanWidth = 128, kLeanHeight = 384;
inline constexpr unsigned kCargoLabelWidth = 400, kCargoLabelHeight = 220, kCargoGoalHeight = 56;
constexpr unsigned CargoLabelHeight(bool goal) { return goal ? kCargoLabelHeight + kCargoGoalHeight : kCargoLabelHeight; }
inline constexpr unsigned kCargoListWidth = 760, kCargoListHeight = 568;
inline constexpr unsigned kPromptsWidth = 600, kPromptRow = 72;
constexpr unsigned PromptsHeight(std::size_t rows) { return 12 + kPromptRow * static_cast<unsigned>(rows) + 48; }
inline constexpr unsigned kCountSize = 160;
inline constexpr unsigned kDarkWidth = 900, kDarkHeight = 360;

enum class Interaction { Truck, Motorcycle, Terminal, TerminalTap, Construction, ConstructionTap, CargoDoesNotFit, LadderTap, RopeRelease,
                         VehicleLoaded, CanteenEmpty, RingTerminal, SceneNoPause, SceneRead, RoomSleep, RoomPack,
                         RoomMorning, RoomNight, RoomMorningNight, RoomNightMorning };

constexpr bool IsRoomGuide(Interaction action) {
    using enum Interaction;
    return action == RoomSleep || action == RoomPack || action == RoomMorning || action == RoomNight ||
           action == RoomMorningNight || action == RoomNightMorning;
}

struct PanelInput {
    std::optional<std::array<float, 2>> pointer;  // pixels from the top left where the laser meets the panel
    bool click = false;                           // the trigger, held; a pull that began off the panel is no click
    bool accept = false;                          // A, held: a click on what the laser aims at, else activates the focused item
    bool back = false;                            // B, held: closes the panel (once for each press)
    float stick_x = 0, stick_y = 0;               // the right stick, up and right positive: moves the focus
    int tab_step = 0;                             // -1 or +1 on the frame a grip is squeezed: the tab before or after
    float seconds = 1.0f / 90;
};

// What a group of settings is about, for the sign beside its name.
enum class PanelSign { View, Body, Gear, Picture, Compare, New, Flask };
struct PanelGroup {
    std::string name;
    PanelSign sign = PanelSign::View;
};

struct PanelSetting {
    std::string label, hint, value;
    bool less = true, more = true;  // false when the value is at its end
    std::size_t group = 0;          // in PanelView::groups; without groups every setting is on one list
    float share = -1;               // where the value lies in its range, 0 to 1; below 0 no bar is drawn
    std::string off, on;            // the two words of a choice, which then takes the place of - and +: "less" is the first. Without it one button, "more"
    bool read_only = false;         // a measurement in place of the controls, with no click or focus
};
struct PanelCheck {
    std::string text;
    int mark = 0;  // 0 none, 1 ok, 2 not ok
    std::string todo{}, result{};                    // what to do and what should come of it, under the text; either may be empty
    std::vector<std::vector<core::ArtShape>> art{};  // the drawings of it, over the two buttons
};
struct PanelControl {
    std::string control, world, menu;
    std::vector<std::vector<core::ArtShape>> art{};  // the drawings of it, under its name
};
// The forms of the picture that he can compare, for a group of their own and for the strip that changes them while he looks at the world.
// The same strip changes one of the settings, which needs no forms.
struct PanelCompare {
    struct Form {
        std::string name, hint;
    };
    std::vector<Form> forms;         // none: nothing to compare, and no strip
    std::size_t group = 0;           // theirs, in PanelView::groups
    std::size_t now = 0;             // the form in use
    std::vector<std::string> facts;  // what the strip says of it, from left to right
    std::string state;               // what is not as usual just now, or empty
    std::vector<std::string> pixels; // a quiet line under the forms, in parts: it is broken only between two of them
    bool strip = false;              // one bar at the foot of the picture is all that is drawn
    bool saved = false;              // the form in use was marked as the best
    std::optional<std::size_t> alone;  // in PanelView::settings: the strip changes this one, in place of the form
};

struct PanelArms {
    std::string hint;
    bool measuring = false, can_measure = true, can_reset = false;
};

struct PanelView {
    std::vector<PanelGroup> groups;
    std::vector<PanelSetting> settings;
    std::string run_title;  // empty with no checks: no list for this run
    std::vector<PanelCheck> checks;
    std::vector<std::string> rehearsals;
    std::size_t selected_rehearsal = 0;
    std::vector<PanelControl> controls;
    std::vector<PanelControl> guide;
    bool run = true;
    std::string recenter_note;
    bool can_recenter = false;
    PanelCompare compare;
    std::string dev_rates{};  // live readings at the top of the development panel only
    int wheel_tutorial = 0;  // in Guide: -1 when tips are disabled, otherwise the player's progress
    std::optional<PanelArms> arms;  // above the numbered rows in Comfort (Hands and body in Dev)
};

struct WristDetailCopy {
    unsigned actions = 0, destinations = 0;
};

enum class PanelTab { Settings, Run, Controls, Guide };

// Where a player left the panel: the tab, what of it was on view and how far down its list was, in pixels.
struct PanelPlace {
    PanelTab tab = PanelTab::Settings;
    std::size_t group = 0;    // of the settings
    bool rehearsals = false;  // the plans to choose from, in place of the list
    float scroll = 0;
};

struct PanelAction {
    enum class Kind { Less, More, Mark, Close, Recenter, Rehearsal, Compare, Form, Best, Whole, SkipWheel, ReplayWheel, MeasureArms, ResetArms } kind;
    std::size_t index = 0;  // the setting, the item or the form of the picture
    int mark = 0;           // for Mark: 1 ok, 2 not ok, 0 cleared
};

class PanelUi {
public:
    PanelUi();  // its own ImGuiContext, with the fonts and the style; the caller's current context stays current
    ~PanelUi();
    PanelUi(const PanelUi&) = delete;
    PanelUi& operator=(const PanelUi&) = delete;

    // One frame: lays out `view`, plays `input` on it, returns what the player did. The draw data is valid until the next
    // call. Without a renderer the frame builds the font atlas itself; with one, the renderer must have set
    // ImGuiBackendFlags_RendererHasTextures on context() before the first frame.
    std::vector<PanelAction> Frame(const PanelInput& input, const PanelView& view);
    // The tab to show at the next Frame, focus and scroll back to the top. Call it when the panel opens: what is down then
    // (trigger, A, B, stick) counts as a press only after it has been let go.
    void Show(PanelTab tab);
    // The same, but as it was left: the list where it stood, and the focus on the first item that is whole on view there.
    void Show(const PanelPlace& place);
    PanelPlace Place() const;  // of the last Frame
    void Appear();  // the next frames unfold the panel: for the moment it opens in front of the player
    void SetLanguage(core::UiLanguage language);
    void SetControls(const core::ControlMap& controls);
    core::UiLanguage language() const;
    // A passive map hint in the panel's upper left, with room for wheel controls when the game HUD is blank.
    void WristGuide(bool full, bool unstable = false, core::Vitals levels = {});
    // One more line, and MonitorHeight, for each battery there is: the player's own, then the vehicle's being driven.
    void WristMonitor(core::Vitals levels, bool unstable, unsigned condition_light = 4, core::RideGauge ride = {},
                      core::SuitBattery suit = {});
    void WristAmmo(const core::AmmoCount& ammo);  // kAmmoWidth by kAmmoHeight
    void FrameCounter(const core::FpsReading& sample, unsigned hz, unsigned sheet_width, unsigned sheet_height);
    void WristCase(const core::CaseLeft& left);   // the same
    void WristTouch();  // kTouchWidth by kTouchHeight: beside a menu on the flat screen, a finger here presses View
    // The objective of now and nothing of the others, in two small lines at most. False when it cannot be written.
    // `way` stands under it, at the right: where the goal is and how far.
    bool WristOrders(std::string_view objective, const core::WristCargo& cargo, bool shortcuts = true, const core::GoalArrow& way = {},
                     core::WheelCue cue = core::WheelCue::Hidden);
    unsigned RideCompass(unsigned heading, const core::GoalArrow& way);
    WristDetailCopy wrist_detail_copy() const;
    void InteractionGuide(Interaction action);
    bool Tip(const core::Lesson& lesson);  // false if its words had to be cut to fit
    bool WheelTip(core::WheelCue cue);
    void LikeSign();                       // kCountSize each way: a thumb up on a dark disc
    bool ProjectGuide(unsigned category, bool can_cycle = true);
    void PlaceMark(bool refused);  // kMarkWidth by kMarkHeight: where the held tool would build
    void LadderAimDot();
    void Observer(unsigned sector);  // Dev: amber eye and bearing, in a kCountSize square
    // A soft line for each hand, up to 1. One alone fills kEdgeWidth by kEdgeHeight; `apart` counts in kEdgeWidth from the left one to
    // the right one, and the picture is that much wider. Returns its width.
    unsigned EdgeLight(float left, float right = 0, float apart = 0);
    // A bow of light, kLeanWidth by kLeanHeight, that bends to the side the load pulls to: longer and brighter up to a `strength` of 1.
    void LeanLight(std::size_t side, float strength);
    // A light as through closed eyelids, kDarkWidth by kDarkHeight, that opens with `breath`, and that the game goes on in a line under it.
    // `light` brings it up. All 0 to 1. `longer` says that it is nearly over.
    void DarkSign(float light, float breath, bool longer);
    // The seconds that are left before a photo, 1 to 9, in a ring. kCountSize square.
    void PhotoCount(unsigned left);
    void ZiplineGuide(unsigned selected, unsigned count);
    void GearWheel(const core::GearList& rows, unsigned selected, std::optional<std::array<float, 2>> ray = {},
                   core::WheelCue cue = core::WheelCue::Hidden);
    // The values of the box in his hand, kCargoLabelWidth by CargoLabelHeight. What is not known for certain is a dash. The last line,
    // only with a goal, is where the piece goes and how far that is.
    void CargoLabel(const core::CargoFacts& facts, const std::optional<core::CargoGoal>& goal = {});
    // The page of his cargo with the lit piece, kCargoListWidth by kCargoListHeight. Null until the game has said what he carries.
    // `refused`: he closed his hand on a piece that it cannot have.
    void CargoList(const core::CargoPage* page, unsigned lit, core::CargoNote note);
    // What a reaching hand may use now with the lit one, kPromptsWidth by PromptsHeight of how many there are.
    void PromptList(const core::PromptCard& card);
    void Sight();  // a fixed 64 by 64 crop in the same corner
    // The circle of a gun's scope in black, kWheelSize square. `radius` is a part of half of that. `hint` says what closes it, and `marks`
    // that the trigger does not.
    void Scope(float radius, bool gun = true, bool hint = false, bool marks = false, const core::scope::Marks& marked = {});
    PanelTab tab() const;
    ImGuiContext* context() const;  // for the GPU drawing, which joins this context
    ImDrawData* draw_data() const;  // after Frame
    std::uint64_t picture() const;  // equal for identical successive layouts, zero before the first
    std::uint64_t page_picture() const;  // as above, but moving the laser over identical content keeps this number

    // Where a named item was drawn in the last Frame, in pixels: x, y, width, height, the part that can be seen. Names:
    // "tab.settings", "tab.run", "tab.controls", "tab.guide", "close", "recenter", "arms.measure", "arms.reset", "group.<i>", "setting.<i>.less", "setting.<i>.more",
    // "check.<i>.ok", "check.<i>.not_ok" and "check.<i>" for the entire checklist row. In the group of the forms of the picture:
    // "compare.start" and "compare.form.<i>". In the strip: "compare.previous", "compare.next", "compare.best" and "compare.back", or
    // "setting.<i>.less", "setting.<i>.more" and "compare.back" when it changes a setting.
    // None when not shown.
    std::optional<std::array<float, 4>> Rect(std::string_view name) const;
    bool FullyVisible(std::string_view name) const;
    void ReadHud(unsigned tile, bool content, bool extend, bool waiting = false, bool unstable = false, core::Vitals levels = {});
    bool ReadGoal(std::string_view text, core::Vitals levels = {});  // false when the full text cannot be displayed
    std::string hovered() const;  // the name under the pointer in the last Frame, or ""

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace render
