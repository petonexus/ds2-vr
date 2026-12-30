#include "ds2/prompt_choice.h"

#include "core/ideas.h"
#include "decima/prompt_icon.h"

namespace ds2 {
namespace {

using core::ControlArt;
using decima::PadButton;
using decima::PromptFunction;

// The world's layout, on foot and in a vehicle.
std::optional<ControlArt> InWorld(const AskedButton& asked) {
    const auto button = static_cast<PadButton>(asked.button);
    switch (static_cast<PromptFunction>(asked.function)) {
        case PromptFunction::Sensor: return ControlArt::Scan;
        case PromptFunction::BreathStop: return ControlArt::Breath;
        case PromptFunction::Fire: return ControlArt::RightTrigger;  // the shoulder button too, for a gun in the other hand
        // First person is always on, and the mod looks far from the wheel. A scope opens as the gun is aimed.
        case PromptFunction::SwitchCamera:
        case PromptFunction::ZoomIn: return ControlArt::Wheel;
        case PromptFunction::ZoomInByScope: return ControlArt::LeftTrigger;
        case PromptFunction::FirstPersonView:
        case PromptFunction::Wheelie: return ControlArt::None;
        case PromptFunction::Shout: return ControlArt::Wheel;
        case PromptFunction::Like: return ControlArt::ThumbUp;
        case PromptFunction::Melee: return ControlArt::BFist;
        case PromptFunction::Reload: return ControlArt::BMagazine;
        case PromptFunction::Pickup:
        case PromptFunction::Transfer:
            if (button == PadButton::Y && !asked.hold) return ControlArt::AHand;
            break;
        case PromptFunction::RideAndGetOff:
        case PromptFunction::Access:
        case PromptFunction::Action:
            if (button == PadButton::X) return ControlArt::XHand;
            break;
        default: break;
    }
    const bool side = asked.function >= decima::kFirstSideAction && asked.function <= decima::kLastSideAction;
    switch (button) {
        // A strap and a piece of cargo are held by the grips. A gun keeps its triggers.
        case PadButton::LeftTrigger: return side ? ControlArt::LeftGrip : ControlArt::LeftTrigger;
        case PadButton::RightTrigger: return side ? ControlArt::RightGrip : ControlArt::RightTrigger;
        case PadButton::LeftShoulder: return asked.hold ? ControlArt::None : ControlArt::Scan;
        case PadButton::RightShoulder: return ControlArt::RightDown;
        case PadButton::LeftStick: return ControlArt::LeftClick;
        case PadButton::RightStick: return ControlArt::None;  // its click is the game's A
        case PadButton::Y: return asked.hold ? ControlArt::Y : ControlArt::A;
        case PadButton::X: return ControlArt::X;
        case PadButton::A: return ControlArt::RightClick;
        case PadButton::B: return ControlArt::B;
        case PadButton::Right: return asked.hold ? ControlArt::EarRight : ControlArt::Y;
        case PadButton::Left: return ControlArt::EarLeft;
        case PadButton::Up: return ControlArt::EarUp;
        case PadButton::Down: return ControlArt::EarDown;
        case PadButton::Start: return asked.hold ? ControlArt::BothClicks : ControlArt::WatchFinger;
        case PadButton::View: return ControlArt::None;
    }
    return {};
}

// A menu keeps the layout of the pad, with the grips as its shoulder buttons.
std::optional<ControlArt> InMenu(const AskedButton& asked) {
    // Lists go by the left stick with the hand at the hip. Any other arrow is the stick of a hand beside the head.
    const bool list = asked.function >= decima::kFirstListArrow && asked.function <= decima::kLastListArrow;
    switch (static_cast<PadButton>(asked.button)) {
        case PadButton::LeftShoulder: return ControlArt::LeftGrip;
        case PadButton::RightShoulder: return ControlArt::RightGrip;
        case PadButton::LeftTrigger: return ControlArt::LeftTrigger;
        case PadButton::RightTrigger: return ControlArt::RightTrigger;
        case PadButton::LeftStick: return ControlArt::LeftClick;
        case PadButton::RightStick: return ControlArt::RightClick;
        case PadButton::Y: return ControlArt::Y;
        case PadButton::X: return ControlArt::X;
        case PadButton::A: return ControlArt::A;
        case PadButton::B: return ControlArt::B;
        case PadButton::Up: return list ? ControlArt::LeftUp : ControlArt::EarUp;
        case PadButton::Down: return list ? ControlArt::LeftDown : ControlArt::EarDown;
        case PadButton::Left: return list ? ControlArt::LeftLeft : ControlArt::EarLeft;
        case PadButton::Right: return list ? ControlArt::LeftRight : ControlArt::EarRight;
        case PadButton::Start: return ControlArt::Menu;
        // The finger on the watch taps it (core::ScreenTouch). Nothing holds it.
        case PadButton::View: return !asked.hold && core::Ideas::On(core::Idea::Touch) ? ControlArt::WatchFinger : ControlArt::None;
    }
    return {};
}

ControlArt Styled(ControlArt art, PictureStyle style) {
    // Apply the swap to the VR control, after choosing any gesture or world-specific action.
    if (style.menu_button != core::MenuButton::LeftMenu) {
        const bool left = style.menu_button == core::MenuButton::LeftStick;
        const auto click = left ? ControlArt::LeftClick : ControlArt::RightClick;
        if (art == ControlArt::Menu) return click;
        if (art == click) return ControlArt::Menu;
        if (art == ControlArt::BothClicks) return left ? ControlArt::MenuRightClick : ControlArt::MenuLeftClick;
    }
    if (!style.hands || style.by_place) switch (art) {  // by its place a button has no letter to put a hand beside
        case ControlArt::AHand: art = ControlArt::A; break;
        case ControlArt::XHand: art = ControlArt::X; break;
        case ControlArt::BFist:
        case ControlArt::BMagazine: art = ControlArt::B; break;
        default: break;
    }
    if (style.by_place) switch (art) {
        case ControlArt::A: return ControlArt::LowerRight;
        case ControlArt::B: return ControlArt::UpperRight;
        case ControlArt::X: return ControlArt::LowerLeft;
        case ControlArt::Y: return ControlArt::UpperLeft;
        default: break;
    }
    return art;
}

}  // namespace

std::optional<ControlArt> PictureOf(const AskedButton& asked, bool world, PictureStyle style) {
    auto known = asked;
    if (known.button > static_cast<int>(PadButton::View) && known.button <= decima::kLastView) known.button = static_cast<int>(PadButton::View);
    const auto art = world ? InWorld(known) : InMenu(known);
    return art ? std::optional(Styled(*art, style)) : std::nullopt;
}

}  // namespace ds2
