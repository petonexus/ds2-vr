// A hand that reaches out answers what the game offers on X, Y and B. One offer: the hand closes, as in core/hand_reach.h. More than
// one: a short list, and the outstretched open hand picks by going down or up.
//
//   - The first of the list is picked where the hand came out, so nothing has to be aimed at. Each `kStep` further down is the next
//     one. Beyond an end the list goes along with the hand, so the way back counts at once.
//   - A pick changes only `kStick` past the middle between two, so a hand that trembles there does not flicker.
//   - The pick is made with an open hand and stands still while the hand closes, for a closing hand moves.
//   - The closing itself, and every reason not to press, are those of ReachUse. It starts afresh with each new pick, so a hand that
//     passes by an offer never presses it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/hand_reach.h"
#include "core/hand_signs.h"
#include "core/pad_lease.h"
#include "core/prompt_list.h"

namespace core {

class PromptPick {
public:
    static constexpr float kStep = .12f, kStick = .02f;  // metres
    // The offers come with two good looks each (ds2/prompt_watch.h), so a missed one never empties them. This is only for a picture
    // or two without a word.
    static constexpr std::uint64_t kGapMs = 120;

    // Once per frame. The game's button to hold down now, or none. The caller says which hand is free, and that a hand which carries
    // a box is open, for it says nothing here.
    std::uint16_t Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
                         const PromptList& offered, bool allowed) {
        moved_.reset();
        if (pressing_) {
            pressing_ = reach_.Follow(now, head, axes, Only(hands, *side_), UseOffer::None, true);
            const auto held = button_;
            if (!pressing_) *this = {};
            return pressing_ ? held : std::uint16_t{0};
        }
        if (!allowed || !head || !axes) {
            *this = {};
            return 0;
        }
        Take(now, offered);
        if (!list_.count) return 0;
        std::array<std::optional<FromEyes>, 2> at;
        for (std::size_t side = 0; side < 2; ++side)
            if (hands[side].grip && hands[side].free) at[side] = PlaceOf(*head, *axes, hands[side].grip->position, side);
        if (side_ && (!at[*side_] || (!ReachUse::Out(*at[*side_]) && !reach_.closing()))) Leave();
        for (std::size_t side = 0; side < 2 && !side_; ++side) {
            if (!at[side] || !ReachUse::Out(*at[side]) || hands[side].curl.grip > kOpen) continue;
            side_ = side;
            top_ = at[side]->up;
        }
        if (!side_) return 0;
        if (hands[*side_].curl.grip <= kOpen) Slide(at[*side_]->up);
        const auto& prompt = list_.items[pick_];
        button_ = prompt.button == PromptButton::X ? kPadX : prompt.button == PromptButton::Y ? kPadY : kPadB;
        pressing_ = reach_.Follow(now, head, axes, Only(hands, *side_), !prompt.ready ? UseOffer::None : prompt.hold ? UseOffer::Hold : UseOffer::Tap, true);
        return pressing_ ? button_ : std::uint16_t{0};
    }

    // The list, for as long as a hand is out before more than one offer and has not pressed yet.
    const PromptList* shown() const { return side_ && list_.count > 1 && !pressing_ ? &list_ : nullptr; }
    std::size_t picked() const { return pick_; }
    bool pressing() const { return pressing_; }
    std::optional<std::size_t> moved() const { return moved_; }  // the hand that has just picked another one

private:
    static constexpr float kOpen = .35f;  // of the grip, as in ReachUse

    static SignHands Only(SignHands hands, std::size_t side) {
        hands[1 - side].free = false;
        return hands;
    }
    void Leave() {
        side_.reset();
        pick_ = 0;
        reach_ = {};
    }
    void Take(std::uint64_t now, const PromptList& offered) {
        if (!offered.count) {
            if (!list_.count || (now >= seen_ && now - seen_ <= kGapMs)) return;
            list_ = {};
            return Leave();
        }
        seen_ = now;
        if (offered == list_) return;
        const auto before = list_.items[pick_];
        const bool chosen = side_.has_value();
        list_ = offered;
        if (!chosen) return;
        // The hand stays on what it has picked, wherever that now stands in the list. If it is gone, or no longer safe to press, or has
        // just become so, the hand has to close anew.
        const auto end = list_.items.begin() + static_cast<std::ptrdiff_t>(list_.count);
        const auto found = std::find_if(list_.items.begin(), end, [&](const Prompt& prompt) { return prompt.Same(before); });
        if (found == end) return Leave();
        const auto place = static_cast<std::size_t>(found - list_.items.begin());
        top_ += kStep * (static_cast<float>(place) - static_cast<float>(pick_));
        pick_ = place;
        if (found->ready != before.ready) reach_ = {};
    }
    void Slide(float up) {
        top_ = std::clamp(top_, up, up + kStep * static_cast<float>(list_.count - 1));
        const float steps = (top_ - up) / kStep;
        if (std::abs(steps - static_cast<float>(pick_)) <= .5f + kStick / kStep) return;
        pick_ = std::min(static_cast<std::size_t>(std::lround(steps)), list_.count - 1);
        reach_ = {};
        moved_ = side_;
    }

    ReachUse reach_;
    PromptList list_;
    std::uint64_t seen_ = 0;
    std::optional<std::size_t> side_, moved_;
    float top_ = 0;          // the height from the eyes at which the first of the list is picked
    std::size_t pick_ = 0;
    std::uint16_t button_ = 0;
    bool pressing_ = false;
};

}  // namespace core
