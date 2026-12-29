#include "ds2/ladder_hands.h"

#include <cmath>
#include <cstdio>

#include "ds2/ladder_top.h"

namespace ds2 {

std::optional<decima::LadderPlace> PlayersLadder(std::uintptr_t player, const std::optional<decima::HandState>& held) noexcept {
    return held && decima::OnLadder(*held) ? PlayersLadder(player) : std::nullopt;
}

std::optional<decima::LadderPlace> PlayersLadder(std::uintptr_t player) noexcept {
    static const auto tables = decima::ResolveLadderTables();
    return tables ? decima::ReadLadder(player, *tables) : std::nullopt;
}

void LadderHands::Follow(const std::optional<decima::LadderPlace>& ladder, const ArmAnchor& anchor,
                         const std::optional<decima::BodyFrame>& body, const ArmSampleTrial& trial, std::uint64_t now) noexcept {
    constexpr std::uint64_t kLeavesMs = 150;  // a hand that lets go is drawn on its way back to the controller
    if (!ladder || !body) {
        *this = {};
        return;
    }
    const auto axis = [&](core::Vec3 world) {
        const auto v = body->Direction(world);
        return core::Vec3{core::Dot(v, anchor.right), core::Dot(v, anchor.up), core::Dot(v, anchor.back)};
    };
    const auto foot = body->Point(ladder->frame.position);
    core::LadderSpot spot{anchor.FromEyes(foot), axis(ladder->frame.right), axis(ladder->frame.up), ladder->width, ladder->rung,
                          ladder->length, -core::Dot(foot, body->Direction(ladder->frame.up))};
    // From the place where the game aims the bone of a hand to the bar, in metres up the ladder and out of it. Measured on the rungs
    // in the pictures of S051/004, with the camera where the simulated head has it: 10 cm over the neutral eyes that all
    // of this is counted from. Without those 10 cm the gloves closed on the air below and behind each rung.
    constexpr float kBarUp = .143f, kBarOut = .048f;
    const auto face = core::Cross(spot.up, spot.across);  // of the ladder: the game may name the rungs' way from either side
    spot.foot = spot.foot + face * (core::Dot(spot.foot, face) > 0 ? -kBarOut : kBarOut);  // the eyes are on the player's side
    // That was a ladder laid down from above. One put up from below stands on its other end, 9.7 m away, which is no whole number of
    // gaps: its bars are 10 cm higher, and his gloves closed on the air just under them (his video of 23 December, 27:17 to 27:22).
    const float bar = spot.first + kBarUp;
    const float first = std::remainder(ladder->stands < 0 && ladder->width > 0 ? ladder->length - bar : bar, core::kRungGap);
    spot.first = first < 0 ? first + core::kRungGap : first;
    spot_ = spot;
    stands_ = ladder->stands;
    at_ = now;
    for (std::size_t side = 0; side < handles_.size(); ++side) {
        if (const auto& hold = trial.ladder()[side]) {
            holds_[side] = hold;
            held_[side] = now;
        } else if (now - held_[side] > kLeavesMs) holds_[side].reset();
        const auto& grip = trial.grips()[side];
        handles_[side] = holds_[side] && grip ? std::optional(core::LadderGrip(spot, *holds_[side], *grip)) : std::nullopt;
    }
}

void LadderHands::Say(core::Json& controls, std::uint64_t now) const {
    constexpr std::uint64_t kFreshMs = 200;
    controls.Add("ladder", true);
    if (LadderTopRefused(now)) controls.Add("ladder_refused", true);
    if (!spot_ || now < at_ || now - at_ > kFreshMs) return;
    const auto& [foot, across, up, width, first, top, body] = *spot_;
    char text[260];
    std::snprintf(text, sizeof text, "[%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,%.4f]", foot.x, foot.y, foot.z, across.x,
                  across.y, across.z, up.x, up.y, up.z, width, first, top, body);
    controls.Raw("ladder_spot", text);
}

std::string LadderHands::Report(const ArmSampleTrial& trial, std::uint64_t now) const {
    core::Json json;
    json.Add("ok", true);
    if (spot_) Say(json, now);
    json.Add("stands", stands_).Raw("end", LadderTopReport());
    constexpr std::array sides{"left", "right"};
    const auto& drawn = trial.report().current;
    for (std::size_t side = 0; side < sides.size(); ++side) {
        if (!holds_[side]) continue;
        const auto& hold = *holds_[side];
        core::Json hand;
        hand.Add("rail", hold.rail).Add("along_m", hold.along).Add("aside_m", hold.aside).Add("all_the_way", trial.on_bar(side));
        if (drawn && drawn->arms[side]) hand.Add("missed_m", drawn->arms[side]->missed);
        json.Raw(sides[side], hand.Text());
    }
    return json.Text();
}

}  // namespace ds2
