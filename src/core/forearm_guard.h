// Shielding with the arms: both fists closed and near each other in front of the mouth or the face, as a block. The game has a
// guard of its own, its two triggers held, so this only says when the arms ask for it.
//
//   - He asked for that pose and not for fists at the chest, where he holds them between blows (28 to 40 cm below the eyes in
//     session S017). In the block he showed there they were 7 to 23 cm below, 13 to 20 cm apart.
//   - Nobody holds a pose. One arm may be a good deal lower than the other, the hands shake, and a hand near the headset is
//     often out of its cameras' sight for a moment. So one arm has to be well up and the other nearly, and once they are up
//     more is forgiven than at the start.
//   - The arms have to stay there: hands that pass on their way to an ear, or swing in a run, are not a shield.
//   - A wrist held up to be read has the forearm across the chest and the thumb down, and an arm that hangs from a bent elbow
//     points forward. Neither is upright.
//   - A hand that carries something only has to be up. What it holds decides how it is turned. The free one beside it makes no
//     block with it, so it may be open.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class ForearmGuard {
public:
    struct Arm {
        std::optional<Pose> grip;  // in the same space as the head: +X to the right, +Y up, -Z forward
        bool loaded = false;       // carries a piece of cargo
        bool fist = false;         // grip and trigger both closed
    };
    static constexpr std::uint64_t kRaiseMs = 100, kDropMs = 200, kLostMs = 300;

    // Once per frame, with the clock of the display.
    void Track(std::uint64_t now, const std::optional<Pose>& head, const std::array<Arm, 2>& arms) {
        if (last_ && (now < *last_ || now - *last_ > kLostMs)) *this = {};
        last_ = now;
        bool moved = false;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& state = sides_[side];
            const auto& arm = arms[side];
            if (head && arm.grip && std::isfinite(Length(arm.grip->position))) {
                state.reach = arm.loaded || arm.fist || arms[1 - side].loaded ? ReachOf(*head, *arm.grip, arm.loaded, side) : Reach::Down;
                state.at = arm.grip->position - head->position;
                state.seen = now;
            } else if (now - state.seen > kLostMs) {
                state.reach = Reach::Down;
            }
            moved |= Length(state.at - state.settled) > kStill;
        }
        const auto [left, right] = std::array{sides_[0].reach, sides_[1].reach};
        // A piece of cargo is as wide as it is. Two fists make one block.
        const bool together = arms[0].loaded || arms[1].loaded || Length(sides_[0].at - sides_[1].at) <= (raised_ ? kStaysNear : kNearEach);
        const bool both = left != Reach::Down && right != Reach::Down && together;
        if (raised_) {
            if (both) up_ = now;
            raised_ = now - up_ <= kDropMs;
            if (raised_) return;
        }
        if (!both || (left != Reach::Up && right != Reach::Up) || moved || !waiting_) {
            waiting_ = both;
            up_ = now;
            for (auto& state : sides_) state.settled = state.at;
        } else if (now - up_ >= kRaiseMs) {
            raised_ = true;
            waiting_ = false;
            up_ = now;
        }
    }
    bool raised() const { return raised_; }

private:
    enum class Reach { Down, Nearly, Up };
    struct Zone {
        float low, upright;  // the hand's height from the eyes in metres, and how much of the forearm's direction is up
    };
    static constexpr Zone kUp{-0.25f, 0.45f}, kNearly{-0.28f, 0.30f};
    static constexpr float kNearEach = 0.30f, kStaysNear = 0.36f;      // between the two hands
    static constexpr float kTop = 0.12f, kNear = 0.08f, kFar = 0.50f;  // up from the eyes, and in front of them
    static constexpr float kAcross = 0.16f, kOut = 0.34f;              // beyond the middle, and out to the arm's own side
    static constexpr float kThumbDown = -0.35f;
    static constexpr float kLoadedLow = -0.42f;
    static constexpr float kStill = 0.10f;  // metres in kRaiseMs: a hand that shakes stays, one on its way does not

    static Reach ReachOf(const Pose& head, const Pose& grip, bool loaded, std::size_t side) {
        auto forward = Rotate(head.orientation, {0, 0, -1});
        // Straight down or up, the top of the head tells where the face points.
        if (std::abs(forward.y) > 0.9f) forward = Rotate(head.orientation, {0, forward.y < 0 ? 1.f : -1.f, 0});
        forward.y = 0;
        const float level = Length(forward);
        if (!(level > 0.1f)) return Reach::Down;
        forward = forward * (1.f / level);
        const auto offset = grip.position - head.position;
        const float depth = Dot(offset, forward), out = Dot(offset, Cross(forward, {0, 1, 0})) * (side ? 1.f : -1.f);
        if (!(depth >= kNear && depth <= kFar && out >= -kAcross && out <= kOut && offset.y <= kTop)) return Reach::Down;
        if (loaded) return offset.y >= kLoadedLow ? Reach::Nearly : Reach::Down;
        // Of a grip pose -Y points from the wrist to the fingers and -Z to the thumb.
        const float upright = -Rotate(grip.orientation, {0, 1, 0}).y, thumb = Rotate(grip.orientation, {0, 0, -1}).y;
        const auto in = [&](const Zone& zone) { return offset.y >= zone.low && upright >= zone.upright && thumb > kThumbDown; };
        return in(kUp) ? Reach::Up : in(kNearly) ? Reach::Nearly : Reach::Down;
    }

    struct Side {
        Reach reach = Reach::Down;
        Vec3 at{}, settled{};
        std::uint64_t seen = 0;
    };
    std::array<Side, 2> sides_{};
    std::optional<std::uint64_t> last_;
    std::uint64_t up_ = 0;  // since when the arms wait to count, or when a raised pair was last seen up
    bool raised_ = false, waiting_ = false;
};

}  // namespace core
