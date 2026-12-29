// A hand that reaches out picks one of the prompts that the game has on X, Y and B, and closes to press it (core/prompt_pick.h).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "xr/body_step.h"

namespace xr {

// The buttons to hold down now. `rests` is that the arms do nothing else. The hand that carries a box says nothing, and the other one is
// free all the same. Cargo beside a hand comes first: it wants the piece and not what stands behind it, also before the game says "near"
// of that very hand.
std::uint16_t BodyFeed::PickPrompt(const Step& s, const std::optional<core::Pose>& head, const std::optional<core::FloorAxes>& axes,
                                   core::SignHands hands, bool rests) {
    bool cargo = false;
    for (std::size_t side = 0; side < 2; ++side) {
        const bool carries = hand_uses_[side] == core::HandUse::Cargo;
        cargo |= !carries && (near_cargo_[side] || cargo_prompt_[side]);
        if (carries) hands[side].curl = {};
    }
    const auto held = moves_.pick.Follow(s.located, head, axes, hands, *prompts_, rests && !cargo);
    if (const auto side = moves_.pick.moved()) walking_ticks_[*side] = {.2f, 12};
    return held;
}

}  // namespace xr
