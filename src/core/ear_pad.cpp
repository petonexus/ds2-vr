#include "core/ear_pad.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace core {
namespace {

// Where the palm of a hand is that holds a controller at the right ear, a little out from it: metres in the axes of the head
// (+X right, +Y up, -Z forward) from the middle between the eyes. The left ear is the same spot mirrored.
constexpr Vec3 kEar{0.14f, -0.04f, 0.07f};
constexpr float kEnter = 0.10f, kLeave = 0.14f;  // metres from it
constexpr float kPush = 0.6f, kRest = 0.3f;      // of a stick's travel
constexpr float kPanRest = 0.15f;               // analog walking starts below the D-pad release threshold
constexpr float kBehind = 0.10f;                // a hand that closes farther behind the eyes than this reaches for the back
constexpr float kCloses = 0.6f, kOpens = 0.4f;   // of the grip's travel
constexpr float kStay = 0.7f;                    // the pressed direction stays while it leans this much of the strongest

// `out` is -1 for the left ear and 1 for the right one.
bool AtEar(const Pose& head, const Pose& grip, bool was, float out) {
    const auto at = Rotate(Conjugate(head.orientation), grip.position - head.position);
    return Length({out * at.x - kEar.x, at.y - kEar.y, at.z - kEar.z}) < (was ? kLeave : kEnter);
}

float Travel(std::int16_t axis) { return std::clamp(axis / 32767.0f, -1.0f, 1.0f); }

float Lean(std::uint16_t button, float x, float y) {
    switch (button) {
        case kPadUp: return y;
        case kPadDown: return -y;
        case kPadLeft: return -x;
        default: return x;
    }
}

// The D-pad button of a stick, or none. `held` is the one it pressed a moment ago.
std::uint16_t Direction(float x, float y, std::uint16_t held) {
    if (std::hypot(x, y) < (held ? kRest : kPush)) return 0;
    const std::uint16_t strongest = std::fabs(x) > std::fabs(y) ? (x > 0 ? kPadRight : kPadLeft) : (y > 0 ? kPadUp : kPadDown);
    return held && Lean(held, x, y) >= kStay * Lean(strongest, x, y) ? held : strongest;
}

}  // namespace

void EarPad::Squeeze(bool may, bool behind, std::optional<float> squeeze) {
    const bool closed = squeeze && *squeeze > (has_squeeze_ ? kOpens : kCloses);
    const bool there = may && hands_[0].at_ear;
    if (!squeeze || (closed && !has_squeeze_ && there && behind)) spent_ = true;  // it holds something, or reaches for the back
    else if (*squeeze <= kOpens) spent_ = false;
    has_squeeze_ = closed && !spent_ && (has_squeeze_ || there);
    marks_ = has_squeeze_ && there;
}

void EarPad::Update(const std::optional<Pose>& head, const std::array<std::optional<Pose>, 2>& grips, PadSample& pad,
                    MenuStick menu, bool world, std::optional<float> squeeze, bool right_stick_available, bool left_squeeze_available) {
    // Opening the wheel leaves the map's page stack unchanged. Only a fresh D-pad left on
    // that map can start it. A selection, a lost controller or a different page ends it.
    const bool closing = (pad.keys.buttons & (kPadA | kPadB | kPadStart)) != 0;
    const bool available = head && grips[0] && !closing;
    const bool on_map = available && menu == MenuStick::TerminalMap;
    const bool can_pan = menu == MenuStick::TerminalMap || menu == MenuStick::RouteMap;
    const auto previous = std::exchange(menu_, menu);
    const bool list = menu == MenuStick::List, was_list = previous == MenuStick::List;
    const bool leaving_wheel = wheel_ && !on_map;
    const bool changed = leaving_wheel || list != was_list;
    // A lost controller sends a synthetic zero. Losing only the head still leaves a real stick
    // for walking, except while a wheel, list or page transition owns its direction.
    const bool navigating = wheel_ || was_list || list || menu == MenuStick::Changing;
    if ((!head && navigating) || (!grips[0] && (navigating || hands_[0].pad || hands_[0].waiting))) {
        left_needs_neutral_ = true;
        hands_[0].waiting = true;
    }
    if (!on_map) wheel_ = false;
    const bool watch = on_map && !wheel_ ? watch_.Follow(*head, WristPanel(*grips[0])) : watch_.Drop();
    if (!watch) watch_ready_ = false;
    // Keep a held direction first, including a scene choice with a controller at each ear.
    const bool choice = menu == MenuStick::Other;
    const std::size_t first = (list || choice || (on_map && wheel_)) && hands_[1].held ? 1 : 0;
    for (const auto side : {first, 1 - first}) {
        auto& hand = hands_[side];
        auto& stick = side == 0 ? pad.sticks.left : pad.sticks.right;
        const float x = Travel(stick.x), y = Travel(stick.y);
        const bool was = hand.at_ear, had = hand.pad;
        const bool presses = side == 0;  // only the left hand turns the map's wheel and the lists, away from the ear too
        const bool tracked = head && grips[side];
        hand.at_ear = tracked && AtEar(*head, *grips[side], was, presses ? -1.0f : 1.0f);
        hand.pad = hand.at_ear && (!presses || !world);
        const float travel = std::hypot(x, y);
        const bool centred = travel <= kRest;
        // The game can already be leaving while the last page report still says map.
        // Keep Start itself and the other controls. End only this pan, through any intervening page.
        if (presses && can_pan && (pad.keys.buttons & kPadStart) &&
            (map_pan_ || (tracked && travel > kPanRest))) closing_pan_ = true;
        const bool returning_pan = presses && (closing_pan_ || (map_pan_ && menu == MenuStick::Analog));
        if (presses && tracked) {
            if (travel <= kPanRest) map_pan_ = closing_pan_ = false;
            else if (can_pan) map_pan_ = true;
        }
        const bool to_left = x < -std::fabs(y);
        // Either ear can navigate. Only one arrow at a time, with the ordinary right stick still free.
        const bool shared = ((on_map || list) && (presses || hand.pad)) || (choice && hand.pad);
        const bool other_arrow = shared && side != first && hands_[first].held;
        // A list owns the stick even while confirming or cancelling. A partly released
        // arrow is still enough analog travel to move the next map or walk on return.
        const bool leaving = menu == MenuStick::Changing || (list && closing) || leaving_wheel;
        // A scene can end without a button or an intermediate page. At either ear
        // retire the old arrow, leaving a fresh push on the first frame available.
        const bool carried = previous != menu && had && hand.pad && hand.held;
        const bool blocked = carried || other_arrow || (leaving && (presses || hand.pad)) || (presses && list && !tracked);
        // A worn stick can rest at .25 under the thumb. Only a return to analog needs
        // the smaller dead zone, including when the hand leaves a map option at the ear.
        const bool analog = presses && !list && !wheel_ && !hand.pad;
        const bool rest = analog && (changed || had || hand.waiting || blocked) ? travel <= kPanRest : centred;
        // The right grip can still request the scanner or scene text while its stick reports a synthetic zero.
        if (!presses && !right_stick_available && (had || hand.pad || hand.waiting)) hand.waiting = true;
        else if (rest && (tracked || !presses || !left_needs_neutral_)) {
            hand.waiting = false;
            if (presses) left_needs_neutral_ = false;
        }
        else if (blocked || (presses && changed) || (hand.pad != had && !(presses && list))) hand.waiting = true;
        // A pan that started before looking at the watch stays a pan. Only a new push
        // to the left starts the wheel. Do not send both a direction and analog motion.
        if (presses && watch && !returning_pan) {
            if (centred) watch_ready_ = true;
            else if (watch_ready_) {
                if (!to_left || hand.waiting) watch_ready_ = false;
                else if (Direction(x, y, 0) == kPadLeft) {
                    wheel_ = true;
                    watch_ready_ = false;
                }
            }
        }
        const bool showed = marks_;
        if (presses) {
            const bool behind = tracked && Rotate(Conjugate(head->orientation), grips[0]->position - head->position).z > kBehind;
            // Losing the binding hides the visor, but is not the open hand that returns a squeeze to the game.
            if (left_squeeze_available) Squeeze(world, behind, squeeze);
            else marks_ = false;
        }
        // A hand that is found there, as when the headset comes back or the hand's tracking returns, did not come: no scan.
        if (!presses && hand.at_ear && !was && hand.away) scan_ = true;
        hand.away = tracked && !hand.at_ear;
        const bool pressing = (hand.pad || (presses && (wheel_ || list))) && !blocked && !hand.waiting && !returning_pan;
        const auto held = std::exchange(hand.held, pressing ? Direction(x, y, hand.held) : std::uint16_t{0});
        if (on_map && !wheel_ && hand.pad && !held && hand.held == kPadLeft) {
            wheel_ = true;
            if (!presses) {
                // The left hand was read first. End its pan without selecting a row.
                pad.sticks.left = {};
                if (map_pan_) hands_[0].waiting = true;
            }
        }
        const auto tick = (hand.held && hand.held != held) || (marks_ && !showed) ? EarTick::Press
                          : hand.at_ear != was           ? (hand.at_ear ? EarTick::Enter : EarTick::Leave)
                                                         : EarTick::None;
        ticks_[side] = std::max(ticks_[side], tick);
        if (blocked || hand.pad || hand.waiting || returning_pan || (presses && ((watch_ready_ && to_left) || wheel_ || list))) stick = {};
        pad.keys.buttons |= hand.held;
    }
}

}  // namespace core
